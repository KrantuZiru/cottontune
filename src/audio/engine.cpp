#include "audio/engine.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <utility>
#include <xmmintrin.h>
#include "audio/drift.h"
#include "dsp/clean.h"

namespace {
constexpr int SLICE = 64;
constexpr int PITCH_EVERY = 480;       // samples: 10 ms
constexpr double LOOK_MS = 2000;      // how often to look for missing devices
constexpr double MARGIN_MS = 3;       // room for a busy PC to be a little late
constexpr double RETRY_MS = 500;
constexpr double FADE_OUT_MS = 60;    // time for the last sound to fade before a device is closed

void raise_to(std::atomic<float>& top, float x) {
    float old = top.load(std::memory_order_relaxed);
    while (x > old && !top.compare_exchange_weak(old, x, std::memory_order_relaxed)) {}
}
float to_db(float x) { return x > 1e-5f ? 20 * std::log10(x) : -100.0f; }

// How old sound should be when it is read. In the worst case a delivery lands just after the read that needed
// it, so there must be enough left over for one whole read.
int target_frames(double rate_in, const Stream& in, const Stream& out) {
    return int((in.period * 1000.0 / in.rate + out.period * 1000.0 / out.rate + MARGIN_MS) * rate_in / 1000);
}
bool has(const std::vector<Device>& list, const std::string& id) {
    return std::any_of(list.begin(), list.end(), [&](auto& d) { return d.id == id; });
}
void spread(const float* lr, float* out, int n, int channels) {
    for (int i = 0; i < n; ++i) {
        if (channels == 1) { out[i] = 0.5f * (lr[2 * i] + lr[2 * i + 1]); continue; }
        out[i * channels] = lr[2 * i];
        out[i * channels + 1] = lr[2 * i + 1];
        for (int c = 2; c < channels; ++c) out[i * channels + c] = 0;
    }
}
}

// One output is the "leader": the cable, or the headset when there is no cable. Its clock and its thread run
// the effects. The headset, when it follows, is fed through a DriftBuffer, and so is the leader by the mic.
// Only the control thread opens, closes and swaps things. To retire a buffer it clears the pointer and waits
// for the leader to finish the callback it is in, so the cable keeps playing while mics come and go.
struct Engine::Impl {
    struct Slot {
        std::string id;
        std::unique_ptr<Stream> stream;
        std::unique_ptr<DriftBuffer> buf;    // mic: mic -> effects. Headset: effects -> headset
        std::unique_ptr<DriftBuffer> rate;   // a leader that does not run at 48 kHz
        bool leads = false;
        int channels = 2, hz = 48000;
        std::string known;                   // the devices this lesson is about
        DriftBuffer::Lesson lesson;
        int past_gaps = 0;                   // from streams closed since
        std::atomic<int> gaps{0};
        double retry_at = 0;
        bool told = false;                   // this problem has been reported
    };

    std::unique_ptr<Backend> backend;
    Params& params;
    VoiceStage voice{params};
    std::unique_ptr<Chain> chain;            // new for every leader, so nothing old is ever heard
    Fade audible_fade{20};
    std::atomic<bool> audible{false};
    std::atomic<bool> busy{false};
    std::atomic<unsigned> rounds{0};
    std::atomic<Slot*> leading{nullptr};     // only this one may run the effects
    std::atomic<DriftBuffer*> mic_buf{nullptr}, mon_buf{nullptr};
    std::atomic<float> in_top{0}, out_top{0};
    std::atomic<float> delay{0}, monitor_delay{0}, reserve{0}, shift{0};
    std::atomic<int> dropouts{0}, state{Status::off};
    static constexpr unsigned SUNG = 1024;   // pitches, one every 10 ms. The newest replace the oldest
    std::array<std::atomic<float>, SUNG> sung{}, tuned{};
    std::atomic<unsigned> sung_at{0};
    unsigned sung_read = 0;                  // window thread only

    // another program's sound: written by its own thread, read by the window
    static constexpr unsigned SONG = 1 << 17;     // 2.7 s
    std::vector<float> song_ring = std::vector<float>(SONG);
    std::atomic<unsigned> song_in{0}, song_out{0};
    int song_channels = 2;
    std::unique_ptr<Stream> song;

    // leader's thread only (the control thread resets them while there is no leader)
    unsigned heard_mic = 0;
    float last_voice = 0, dying = 0;
    int since_pitch = 0;

    // control thread only
    unsigned mics_opened = 0;
    double look_again = 0, gain_now = 0;
    Slot mic, cable, monitor;
    std::vector<Device> ins, outs;
    int past_dropouts = 0;
    double off_at = -1, monitor_off_at = -1;

    std::mutex lock;                         // guards the wishes and events; never taken on an audio thread
    std::string want_mic, want_cable, want_monitor;
    float want_gain = 0;
    bool want_on = false, wishes_changed = true;
    std::vector<Event> events;

    Impl(std::unique_ptr<Backend> b, Params& p) : backend(std::move(b)), params(p), chain(std::make_unique<Chain>(p, &voice)) {}

    // ---- audio threads ----
    void lead(DriftBuffer* rate, int rate_out, float* out, int frames, int channels, bool to_monitor) {
        _mm_setcsr(_mm_getcsr() | 0x8040);   // tiny numbers count as zero: they are slow and inaudible
        busy.store(true);
        DriftBuffer* from_mic = mic_buf.load();
        DriftBuffer* follower = mon_buf.load();
        const float open = audible.load() ? 1.0f : 0.0f;
        float voice[SLICE], main_lr[2 * SLICE], mon_lr[2 * SLICE], tmp[2 * SLICE];
        const float* mine = to_monitor ? mon_lr : main_lr;
        float top = 0;
        const double now = backend->now_ms();
        if (const unsigned who = from_mic ? from_mic->tag : 0; who != heard_mic) {
            heard_mic = who;
            dying = last_voice;                  // let the old mic's last sound die away instead of cutting it
        }
        if (from_mic) from_mic->begin_pull(rate ? int(frames * RATE / rate_out) : frames, now);
        auto make = [&](int n) {
            if (from_mic) from_mic->pull(voice, n);
            else std::fill_n(voice, n, 0.0f);
            for (int i = 0; i < n; ++i) { voice[i] += dying; dying *= 0.98f; }
            last_voice = voice[n - 1];
            chain->process(voice, n, main_lr, mon_lr);
            if ((since_pitch += n) >= PITCH_EVERY) {
                since_pitch -= PITCH_EVERY;
                const unsigned at = sung_at.load(std::memory_order_relaxed);
                sung[at % SUNG].store(chain->sung_hz(), std::memory_order_relaxed);
                tuned[at % SUNG].store(chain->tuned_hz(), std::memory_order_relaxed);
                sung_at.store(at + 1, std::memory_order_release);
            }
            for (int i = 0; i < n; ++i) {
                const float g = audible_fade.next(open);
                for (int c = 2 * i; c < 2 * i + 2; ++c) {
                    main_lr[c] *= g; mon_lr[c] *= g;
                    top = std::max(top, std::abs(main_lr[c]));
                }
            }
            if (follower) follower->push(mon_lr, n, now);
        };
        for (int done = 0; done < frames;) {
            const int n = std::min(SLICE, frames - done);
            if (rate) {
                while (rate->ready() < n + 1) { make(SLICE); rate->push(mine, SLICE); }
                rate->pull(tmp, n);
                spread(tmp, out + done * channels, n, channels);
            } else {
                make(n);
                spread(mine, out + done * channels, n, channels);
            }
            done += n;
        }
        raise_to(out_top, top);
        rounds.fetch_add(1);
        busy.store(false);
    }
    void follow(DriftBuffer& buf, float* out, int frames, int channels) {
        _mm_setcsr(_mm_getcsr() | 0x8040);
        float lr[2 * SLICE];
        buf.begin_pull(frames, backend->now_ms());
        for (int done = 0; done < frames;) {
            const int n = std::min(SLICE, frames - done);
            buf.pull(lr, n);
            spread(lr, out + done * channels, n, channels);
            done += n;
        }
    }
    void listen(DriftBuffer& buf, const float* in, int frames, int channels) {
        _mm_setcsr(_mm_getcsr() | 0x8040);
        float m[256], top = 0;
        const double now = backend->now_ms();
        for (int done = 0; done < frames;) {
            const int n = std::min(256, frames - done);
            for (int i = 0; i < n; ++i) {
                float s = 0;
                for (int c = 0; c < channels; ++c) s += in[(done + i) * channels + c];
                m[i] = std::isfinite(s) ? s / float(channels) : 0.0f;
                top = std::max(top, std::abs(m[i]));
            }
            buf.push(m, n, now);
            done += n;
        }
        raise_to(in_top, top);
    }

    // ---- control thread ----
    void take_the_lead(Slot& s) {            // the old leader is closed by now, so nothing here is in use
        voice.restart();
        chain = std::make_unique<Chain>(params, &voice);
        audible_fade = Fade{20};
        heard_mic = 0;
        last_voice = dying = 0;
        leading.store(&s);
    }
    void tell(Event e) { std::lock_guard g(lock); events.push_back(std::move(e)); }

    void retire(std::atomic<DriftBuffer*>& p) {
        if (!p.exchange(nullptr)) return;
        const unsigned r = rounds.load();
        while (busy.load() && rounds.load() == r) std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    void close(Slot& s) {
        if (!s.stream) return;
        if (&s == &mic) retire(mic_buf);
        if (&s == &monitor) retire(mon_buf);
        const int gaps_now = s.stream->gaps.load();
        s.stream.reset();
        if (leading.load() == &s) leading.store(nullptr);
        s.past_gaps += gaps_now;
        if (s.buf) past_dropouts += s.buf->underruns();
        if (s.buf && &s == &monitor) s.lesson = s.buf->lesson();     // Hear myself is switched often
        s.buf.reset();
        s.rate.reset();
        s.id.clear();
    }
    Stream* leader() { return cable.stream ? cable.stream.get() : monitor.stream && monitor.leads ? monitor.stream.get() : nullptr; }

    void failed(Slot& s, Event::Role role, const std::string& why) {
        s.retry_at = backend->now_ms() + RETRY_MS;
        if (!s.told) tell({Event::error, role, why});
        s.told = true;
    }
    void open_output(Slot& s, Event::Role role, const std::string& id, bool leads) {
        std::string why;
        const bool to_monitor = role == Event::monitor;
        auto ready = [&](const Stream& st) {
            s.channels = st.channels;
            s.hz = st.rate;
            if (!leads) {
                s.buf = std::make_unique<DriftBuffer>(RATE, st.rate, target_frames(RATE, *cable.stream, st), 2);
                if (const std::string pair = cable.id + "\n" + id; s.known != pair) { s.known = pair; s.lesson = {}; }
                s.buf->learn(s.lesson);
            }
            else if (st.rate != int(RATE)) s.rate = std::make_unique<DriftBuffer>(RATE, st.rate, 0, 2, false);
        };
        s.stream = backend->open_output(id, ready, [this, leads, to_monitor, &s](float* out, int frames) {
            if (leads && leading.load() != &s) std::fill_n(out, size_t(frames) * size_t(s.channels), 0.0f);
            else if (leads) lead(s.rate.get(), s.hz, out, frames, s.channels, to_monitor);
            else follow(*s.buf, out, frames, s.channels);
        }, why);
        if (!s.stream) { s.buf.reset(); s.rate.reset(); failed(s, role, why); return; }
        s.id = id; s.leads = leads; s.told = false;
        if (!leads) { mon_buf.store(s.buf.get()); return; }
        if (to_monitor) close(cable); else if (monitor.stream) close(monitor);
        close(mic);                         // its buffer was sized for the old leader
        take_the_lead(s);
    }
    void open_mic(const std::string& id, float gain) {
        std::string why;
        auto ready = [&](const Stream& st) {
            mic.channels = st.channels;
            const Stream* to = leader();
            mic.buf = std::make_unique<DriftBuffer>(st.rate, RATE, target_frames(st.rate, st, to ? *to : st));
            mic.buf->tag = ++mics_opened;
        };
        params.set(P::input_gain_db, gain);
        gain_now = gain;
        mic.stream = backend->open_input(id, ready, [this](const float* in, int frames) {
            listen(*mic.buf, in, frames, mic.channels);
        }, why);
        if (!mic.stream) { mic.buf.reset(); failed(mic, Event::mic, why); return; }
        mic.id = id; mic.told = false;
        mic_buf.store(mic.buf.get());
    }

    // A device that vanished from Windows is "lost"; one that is merely restarting is reopened quietly.
    void check(Slot& s, Event::Role role, const std::string& wanted, bool present) {
        if (wanted.empty() || present || s.told) return;
        s.told = true;
        tell({Event::lost, role, wanted});
    }

    void service() {
        const double now = backend->now_ms();
        std::string w_mic, w_cable, w_monitor;
        float gain;
        bool on, fresh;
        {
            std::lock_guard g(lock);
            w_mic = want_mic; w_cable = want_cable; w_monitor = want_monitor; gain = want_gain; on = want_on;
            fresh = std::exchange(wishes_changed, false);
        }
        const bool plugged = backend->take_changed();
        if (plugged) tell({Event::devices, Event::mic, ""});
        const auto dead = [](Slot& s) { return s.stream && !s.stream->alive(); };
        const bool any_dead = dead(mic) || dead(cable) || dead(monitor);
        // Windows can miss telling about a change, or give an empty list while it resets, so keep looking while
        // something is missing.
        const bool missing = on && now >= look_again && (!mic.stream || !cable.stream);
        if (fresh || plugged || any_dead || missing) {
            auto new_ins = backend->devices(false), new_outs = backend->devices(true);
            if (missing && !plugged && (new_ins != ins || new_outs != outs)) tell({Event::devices, Event::mic, ""});
            ins = std::move(new_ins);
            outs = std::move(new_outs);
            look_again = now + LOOK_MS;
        }
        if (fresh || plugged || any_dead) {
            for (Slot* s : {&mic, &cable, &monitor}) { s->retry_at = 0; if (fresh) s->told = false; }
        }

        if (!on) {
            audible.store(false);
            if (off_at < 0) off_at = now;
            if (now - off_at >= FADE_OUT_MS) { close(monitor); close(cable); close(mic); }
            state.store(Status::off);
            publish();
            return;
        }
        off_at = -1;
        audible.store(true);

        const bool cable_here = !w_cable.empty() && has(outs, w_cable);
        const bool monitor_here = !w_monitor.empty() && has(outs, w_monitor);
        const bool mic_here = !w_mic.empty() && has(ins, w_mic);
        check(cable, Event::cable, w_cable, cable_here);
        check(mic, Event::mic, w_mic, mic_here);
        bool listening = params.on(P::monitor_on);
        if (listening && !w_monitor.empty() && !monitor_here) {
            check(monitor, Event::monitor, w_monitor, false);
            params.set(P::monitor_on, 0);
            listening = false;
        }
        if (listening) monitor_off_at = -1;
        else if (monitor_off_at < 0) monitor_off_at = now;
        const bool keep_monitor = monitor_here && (listening || (monitor.stream && now - monitor_off_at < FADE_OUT_MS));
        // The headset leads when there is no cable, or when it refuses to open.
        const auto monitor_leads = [&] { return !cable.stream && (!cable_here || cable.told); };

        if (cable.stream && (dead(cable) || !cable_here || cable.id != w_cable)) { close(monitor); close(mic); close(cable); }
        if (monitor.stream && (dead(monitor) || !keep_monitor || monitor.id != w_monitor || monitor.leads != monitor_leads())) {
            if (monitor.leads) close(mic);
            close(monitor);
        }
        if (mic.stream && (dead(mic) || !mic_here || mic.id != w_mic)) close(mic);

        if (cable_here && !cable.stream && now >= cable.retry_at) open_output(cable, Event::cable, w_cable, true);
        if (listening && monitor_here && !monitor.stream && (monitor_leads() || cable.stream) && now >= monitor.retry_at)
            open_output(monitor, Event::monitor, w_monitor, monitor_leads());
        if (mic_here && !mic.stream && now >= mic.retry_at) open_mic(w_mic, gain);
        if (mic.stream && gain != gain_now) { params.set(P::input_gain_db, gain); gain_now = gain; }

        const bool ok = (w_mic.empty() || mic.stream) && (w_cable.empty() || cable.stream) &&
                        (!listening || w_monitor.empty() || monitor.stream);
        state.store(ok ? Status::running : Status::recovering);
        publish();
    }

    void publish() {
        const float in = mic.buf ? mic.buf->delay_ms() : 0;
        reserve.store(cable.stream ? cable.stream->delay_ms() : 0);
        shift.store(chain->voice_shift());
        delay.store(cable.stream ? in + chain->delay_ms() + cable.stream->delay_ms() : 0);
        monitor_delay.store(!monitor.stream ? 0 : in + chain->monitor_delay_ms() + monitor.stream->delay_ms() +
                            (monitor.buf ? monitor.buf->delay_ms() : 0));
        int lost = 0;
        for (Slot* s : {&mic, &cable, &monitor}) {
            s->gaps.store(s->past_gaps + (s->stream ? s->stream->gaps.load() : 0));
            lost += s->gaps.load();
        }
        dropouts.store(past_dropouts + lost + (mic.buf ? mic.buf->underruns() : 0) + (monitor.buf ? monitor.buf->underruns() : 0));
    }
};

Engine::Engine(std::unique_ptr<Backend> b) : d_(std::make_unique<Impl>(std::move(b), params)) {
    d_->backend->attach([this] { d_->service(); });
}
Engine::~Engine() {
    stop_hearing();
    d_->backend->detach();
    d_->close(d_->monitor);
    d_->close(d_->cable);
    d_->close(d_->mic);
}

std::vector<Device> Engine::devices(bool output) { return d_->backend->devices(output); }

void Engine::route(std::string mic, std::string cable, std::string monitor, float gain) {
    std::lock_guard g(d_->lock);
    d_->want_gain = gain;
    if (mic == d_->want_mic && cable == d_->want_cable && monitor == d_->want_monitor) return;
    d_->want_mic = std::move(mic);
    d_->want_cable = std::move(cable);
    d_->want_monitor = std::move(monitor);
    d_->wishes_changed = true;
}
void Engine::start() { std::lock_guard g(d_->lock); d_->want_on = d_->wishes_changed = true; }
void Engine::stop() { std::lock_guard g(d_->lock); d_->want_on = false; }

Status Engine::status() {
    Status s;
    {
        std::lock_guard g(d_->lock);
        const auto now = Status::State(d_->state.load());
        s.state = !d_->want_on ? Status::off : now == Status::off ? Status::recovering : now;   // just started
    }
    s.in_db = std::max(-100.0f, to_db(d_->in_top.exchange(0)) + params.get(P::input_gain_db));
    s.out_db = to_db(d_->out_top.exchange(0));
    s.voice_shift = d_->shift.load();
    s.delay_ms = d_->delay.load();
    s.monitor_delay_ms = d_->monitor_delay.load();
    s.dropouts = d_->dropouts.load();
    s.cable_reserve_ms = d_->reserve.load();
    s.mic_gaps = d_->mic.gaps.load();
    s.cable_gaps = d_->cable.gaps.load();
    s.headset_gaps = d_->monitor.gaps.load();
    return s;
}

VoiceStage& Engine::voice() { return d_->voice; }

std::vector<Event> Engine::events() { std::lock_guard g(d_->lock); return std::exchange(d_->events, {}); }

std::vector<Engine::Sung> Engine::sung() {
    const unsigned at = d_->sung_at.load(std::memory_order_acquire);
    if (at - d_->sung_read > 900) d_->sung_read = at - 900;      // nobody looked for a while: only the last 9 s
    std::vector<Sung> r;
    for (; d_->sung_read != at; ++d_->sung_read) {
        const size_t i = d_->sung_read % Impl::SUNG;
        r.push_back({d_->sung[i].load(std::memory_order_relaxed), d_->tuned[i].load(std::memory_order_relaxed)});
    }
    return r;
}

// ---- another program's sound ----
std::vector<Program> Engine::programs() { return d_->backend->programs(); }
bool Engine::hear(const std::string& program, std::string& error) {
    stop_hearing();
    d_->song_out.store(d_->song_in.load());
    d_->song = d_->backend->open_program(program, [this](const Stream& s) { d_->song_channels = s.channels; },
        [d = d_.get()](const float* in, int frames) {
            const unsigned out = d->song_out.load(std::memory_order_acquire);
            unsigned at = d->song_in.load(std::memory_order_relaxed);
            for (int i = 0; i < frames && at - out < Impl::SONG; ++i, ++at) {     // full: nobody is listening, so let it go
                float s = 0;
                for (int c = 0; c < d->song_channels; ++c) s += in[i * d->song_channels + c];
                d->song_ring[at % Impl::SONG] = s / float(d->song_channels);
            }
            d->song_in.store(at, std::memory_order_release);
        }, error);
    return d_->song != nullptr;
}
void Engine::stop_hearing() { d_->song.reset(); d_->song_out.store(d_->song_in.load()); }
bool Engine::hearing() const { return d_->song && d_->song->alive(); }
std::vector<float> Engine::song() {
    const unsigned to = d_->song_in.load(std::memory_order_acquire);
    unsigned at = d_->song_out.load(std::memory_order_relaxed);
    std::vector<float> r;
    r.reserve(to - at);
    for (; at != to; ++at) r.push_back(d_->song_ring[at % Impl::SONG]);
    d_->song_out.store(to, std::memory_order_release);
    return r;
}
