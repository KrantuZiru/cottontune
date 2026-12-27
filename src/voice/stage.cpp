#include "voice/stage.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include "dsp/judge.h"
#include "dsp/resample.h"

namespace {
using Floats = std::vector<float>;
constexpr int MS = 48;                     // samples
constexpr int STEP = 10 * MS;              // one pitch
constexpr int PAST = 100;                  // steps the model hears before the chunk: 1 s
constexpr int EXTRA_MS = 40;               // made before each chunk, for joining
constexpr int JOIN_MS = 20, SEEK_MS = 10;  // the crossfade, and how far to look for the best place for it
constexpr int LAG = 2;                     // the pitch is heard about 20 ms after it was sung
constexpr int AGAIN = 30;                  // steps before the chunk whose pitch is judged once more
constexpr int SLOTS = 32;                  // chunks kept
constexpr int RING = 1 << 18;              // 5.5 s of the real voice
constexpr int PITCHES = 512;
constexpr int SPARE_LEAST = 15 * MS, SPARE_MORE = 5 * MS, RAMP = 10 * MS;

using Cut = VoiceStage::Cut;
constexpr Cut CUTS[2][3] = {{{80, 0, 80}, {160, 0, 160}, {320, 0, 320}}, {{80, 60, 160}, {160, 60, 320}, {240, 60, 320}}};

double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// One stretch of singing with one voice. Both threads use it without waiting for each other: the audio thread
// writes the real voice and reads the new one, the worker does the opposite. Positions only ever grow.
struct Session {
    const int chunk, ahead;                // samples
    const int spare_most;
    // audio thread to worker
    std::vector<std::atomic<float>> heard = std::vector<std::atomic<float>>(RING), pitch = std::vector<std::atomic<float>>(PITCHES), times = std::vector<std::atomic<float>>(PITCHES), exact = std::vector<std::atomic<float>>(PITCHES);
    std::atomic<int64_t> pos{0};
    // worker to audio thread. Each chunk comes with a spill: how it would fade out if the next one is late
    std::vector<std::atomic<float>> made, spill;
    std::array<std::atomic<int64_t>, SLOTS> ready{};       // number of the chunk in this slot, plus one
    std::atomic<bool> counting{true};
    std::atomic<bool> quiet{true};
    std::atomic<int64_t> done{0};          // chunks dealt with
    std::atomic<int> spare;                // samples left for the worker after a chunk is complete
    double hold_ms = 0;                    // what joining and changing the rate add

    // audio thread only
    enum { silent, playing, spilling } now = silent;
    int64_t resume = 0;
    float gain = 0;
    int64_t last_out = -1;
    int late = 0;                          // since process() last looked
    bool missed = false;                   // a chunk came late, and the time left for the worker hasn't been raised yet
    int64_t arrived = -1;                  // how late it was

    Session(const Cut& cut, int spare_samples)
        : chunk(cut.chunk_ms * MS), ahead(cut.ahead_ms * MS), spare_most(chunk / 2), made(size_t(SLOTS * chunk)), spill(size_t(SLOTS * JOIN_MS * MS)),
          spare(std::clamp(spare_samples, SPARE_LEAST, spare_most)) {}

    int64_t whole(int64_t p) const { return std::max<int64_t>(p - ahead, 0) / chunk; }     // chunks that can be made
    bool has(int64_t k) const { return k >= 0 && ready[size_t(k % SLOTS)].load(std::memory_order_acquire) == k + 1; }

    // Gives one sample of the new voice. `p` is the position of the sample that just came in.
    float next(int64_t p) {
        int64_t j = p - ahead - chunk - spare.load(std::memory_order_relaxed);
        if (j < 0) return 0;
        int64_t k = j / chunk;
        int64_t i = j - k * chunk;
        if (i == 0 && j >= resume && !has(k)) {
            late += counting.load(std::memory_order_relaxed);
            if (now == playing) now = spilling;
            missed = true;
            arrived = -1;
        }
        if (missed && arrived < 0 && has(k)) arrived = i;
        if (now == silent && j >= resume && has(k)) {
            if (std::exchange(missed, false)) {        // leave more time from now on, by going back a little
                const int more = int(std::min<int64_t>(arrived + SPARE_MORE, spare_most - spare.load(std::memory_order_relaxed)));
                spare.fetch_add(more, std::memory_order_relaxed);
                resume = std::max(k * chunk, j - more + 1);
                return 0;
            }
            now = playing;
            gain = 0;
        }
        if (now == playing) {
            gain = std::min(1.0f, gain + 1.0f / RAMP);
            last_out = j;
            return gain * made[size_t(j % (SLOTS * chunk))].load(std::memory_order_relaxed);
        }
        if (now == spilling) {
            if (i < JOIN_MS * MS) return gain * spill[size_t((k - 1) % SLOTS * (JOIN_MS * MS) + i)].load(std::memory_order_relaxed);
            now = silent;
        }
        return 0;
    }
};

// Joins the model's chunks into one unbroken sound
class Joiner {
public:
    Joiner(int rate, const Cut& cut) : n_(rate * cut.chunk_ms / 1000), ahead_(rate * cut.ahead_ms / 1000), whole_(rate * (cut.model_ms + EXTRA_MS) / 1000), join_(rate * JOIN_MS / 1000), seek_(rate * SEEK_MS / 1000), to48_(rate, 48000) {
        up_.resize(size_t(join_));
        for (int i = 0; i < join_; ++i) up_[size_t(i)] = float(std::pow(std::sin(0.5 * std::numbers::pi * i / join_), 2));
    }
    double hold_ms(int rate) const { return JOIN_MS + SEEK_MS / 2.0 + to48_.latency() * 1000 / rate; }
    void forget() { tail_.clear(); }       // the next chunk doesn't follow the last one
    void add(Floats y, Floats& out, Floats& spill) {
        if (int(y.size()) != whole_) throw std::runtime_error("The voice model gave an unexpected amount of sound.");
        for (float& s : y) s = std::isfinite(s) ? std::clamp(s, -4.0f, 4.0f) : 0.0f;
        const float* z = y.data() + y.size() - size_t(ahead_ + n_ + join_ + seek_);
        const int from = tail_.empty() ? seek_ / 2 : best(z);
        z += from;
        Floats now(z, z + n_);
        for (int i = 0; i < join_; ++i) now[size_t(i)] = now[size_t(i)] * up_[size_t(i)] + (tail_.empty() ? 0 : tail_[size_t(i)] * (1 - up_[size_t(i)]));
        if (tail_.empty()) to48_.clear();
        tail_.assign(z + n_, z + n_ + join_);
        out.clear();
        to48_.push(now.data(), now.size(), out);
        Floats fading = tail_;
        for (int i = 0; i < join_; ++i) fading[size_t(i)] *= 1 - up_[size_t(i)];
        Resampler after = to48_;
        spill.clear();
        after.push(fading.data(), fading.size(), spill);
    }
private:
    int best(const float* z) const {       // where the new chunk's waveform lines up with the end of the last one
        int at = seek_ / 2;
        double most = -1e30;
        for (int s = 0; s <= seek_; ++s) {
            double fit = 0, size = 1e-8;
            for (int i = 0; i < join_; ++i) { fit += double(z[s + i]) * tail_[size_t(i)]; size += double(z[s + i]) * z[s + i]; }
            if (const double v = fit / std::sqrt(size); v > most + 1e-9) { most = v; at = s; }
        }
        return at;
    }
    int n_, ahead_, whole_, join_, seek_;
    Resampler to48_;
    Floats up_, tail_;
};
}

std::vector<float> Converter::sing(const std::vector<float>&, const std::vector<Step>&, bool) { throw std::runtime_error("This voice can't sing that way."); }

struct VoiceStage::Impl {
    const Params& params;
    std::atomic<bool> chosen{false}, settled{true};
    std::atomic<int> state{off};
    std::atomic<int> late{0};
    std::atomic<float> hz{0}, delay{0};
    std::atomic<Session*> live{nullptr};
    std::atomic<bool> busy{false};
    std::atomic<unsigned> rounds{0};
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    mutable std::mutex lock;               // guards the wishes; never taken on an audio thread
    std::optional<Loader> want;            // an empty Loader means none
    bool renew = false, quit = false;
    std::string why;
    std::thread worker;

    // worker only
    Loader loader;
    std::unique_ptr<Converter> voice;
    std::optional<Converter::Flow> flow;   // for a voice that remembers
    Cut shape{};                           // how the sound is cut up now
    std::unique_ptr<Session> session;
    std::unique_ptr<Joiner> joiner;
    Resampler to16{48000, 16000};
    int speed = 0, spare = 0;
    int64_t next = 0;                      // chunk
    Floats judged = Floats(size_t(PITCHES));                // the pitch of each step, once more is known
    bool fresh = true;                     // nothing judged yet, or some was skipped

    explicit Impl(const Params& p) : params(p) {}
    ~Impl() { CloseHandle(wake); }

    static const Cut& cut(int speed) { return CUTS[speed / 3][speed % 3]; }
    int speed_wanted() const { return int(std::lround(params.get(P::voice_speed))) + (params.on(P::voice_smooth) ? 3 : 0); }

    // Takes the session away from the audio thread, and waits until it has let go
    void take_away() {
        if (!live.exchange(nullptr)) return;
        const unsigned r = rounds.load();
        while (busy.load() && rounds.load() == r) std::this_thread::yield();
    }
    void drop_session(bool let_it_fade) {
        if (!session) return;
        session->counting.store(false);
        if (let_it_fade && live.load())
            for (const double stop = now_ms() + 600; !session->quiet.load() && now_ms() < stop;) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        take_away();
        session.reset();
    }
    void open_session() {
        session = std::make_unique<Session>(shape, spare);
        if (flow) session->hold_ms = flow->behind_ms;
        else {
            joiner = std::make_unique<Joiner>(voice->rate(), shape);
            session->hold_ms = joiner->hold_ms(voice->rate()) + to16.latency() / MS;
        }
        next = 0;
        fresh = true;
        live.store(session.get());
    }
    bool still_wanted() { std::lock_guard g(lock); return !want && !quit; }
    void failed(const std::string& reason) {
        voice.reset();
        if (session) session->counting.store(false);
        std::lock_guard g(lock);
        if (want) return;                  // something newer has been chosen
        why = reason;
        state.store(VoiceStage::failed);
    }

    void load() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
        voice.reset();                     // first, so that two never fill the graphics card at once
        drop_session(true);
        joiner.reset();
        speed = speed_wanted();
        try {
            voice = loader(cut(speed));
            if (!voice) throw std::runtime_error("The voice couldn't be loaded.");
            flow = voice->flow();
            shape = flow ? Cut{flow->chunk_ms, flow->ahead_ms, 0} : cut(speed);
            const int steps = PAST + shape.model_ms / 10;
            const Floats quiet(size_t(flow ? (flow->past_ms + flow->chunk_ms + flow->ahead_ms) * MS : steps * 160)), none(static_cast<size_t>(steps));
            double most = 0;               // the first runs are slow, and show nothing about the rest
            for (int i = 0; i < 6; ++i) {
                const double t = now_ms();
                if (flow) voice->sing(quiet, std::vector<Converter::Step>(size_t(shape.chunk_ms / 10)), i == 0);
                else voice->convert(quiet, none);
                if (i > 1) most = std::max(most, now_ms() - t);
            }
            spare = int(2 * most + 15) * MS;     // the card slows down to save power when there are pauses between chunks
        }
        catch (const std::exception& e) { failed(e.what()); return; }
        catch (...) { failed("The voice couldn't be loaded."); return; }
        if (!still_wanted()) return;
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);        // while changing: behind only the sound itself
        open_session();
        std::lock_guard g(lock);
        if (!want) state.store(ready);
    }

    // The pitch the new voice should have in the last n steps before step `end`
    void judge_again(const Session& s, const float* x_end, int64_t end, int n, bool first) {
        n = int(std::min<int64_t>(n, end));
        Floats heard(static_cast<size_t>(n)), hz(static_cast<size_t>(n));
        const auto at = [&](const std::vector<std::atomic<float>>& v, int i) { return v[size_t((end - n + std::min(i, n - 1)) % PITCHES)].load(std::memory_order_relaxed); };
        for (int i = 0; i < n; ++i) heard[size_t(i)] = at(s.pitch, i);
        const int known = first ? 0 : std::min(LAG, n);          // judged better last time, with more to go by before them
        for (int i = 0; i < known; ++i) hz[size_t(i)] = judged[size_t((end - n + i) % PITCHES)] / std::max(at(s.times, i + LAG), 0.01f);
        judge(x_end - n * STEP, n, heard.data(), known, hz.data());
        for (int i = known; i < n; ++i) {
            const float f = at(s.pitch, i + LAG), now = hz[size_t(i)];
            const bool keep = at(s.exact, i + LAG) > 0 && f > 0 && now > 0 && std::abs(std::log2(now / f)) < 0.25f;
            judged[size_t((end - n + i) % PITCHES)] = (keep ? f : now) * at(s.times, i + LAG);
        }
    }

    void keep(int64_t k, const Floats& out, const Floats& spill) {
        Session& s = *session;
        const size_t slot = size_t(k % SLOTS);
        for (size_t i = 0; i < out.size(); ++i) s.made[slot * out.size() + i].store(out[i], std::memory_order_relaxed);
        for (size_t i = 0; i < spill.size(); ++i) s.spill[slot * spill.size() + i].store(spill[i], std::memory_order_relaxed);
        s.ready[slot].store(k + 1, std::memory_order_release);
    }
    bool written_over(int64_t from) const { return session->pos.load(std::memory_order_acquire) - std::max<int64_t>(from, 0) > RING - STEP; }
    Floats heard(int64_t from, int64_t end) const {
        Floats x(size_t(end - from));
        for (int64_t i = std::max<int64_t>(from, 0); i < end; ++i) x[size_t(i - from)] = session->heard[size_t(i % RING)].load(std::memory_order_relaxed);
        return x;
    }

    void sing(int64_t k) {                 // the next chunk of a voice that remembers
        const Session& s = *session;
        const int64_t start = k * s.chunk, end = start + s.chunk + s.ahead, from = start - flow->past_ms * MS;
        const Floats x = heard(from, end);
        std::vector<Converter::Step> steps(size_t(s.chunk / STEP));
        for (size_t i = 0; i < steps.size(); ++i) {
            const size_t f = size_t(std::min(start / STEP + int64_t(i) + LAG, end / STEP - 1) % PITCHES);
            steps[i] = {s.pitch[f].load(std::memory_order_relaxed), s.times[f].load(std::memory_order_relaxed), s.exact[f].load(std::memory_order_relaxed) > 0};
        }
        if (written_over(from)) { fresh = true; return; }
        Floats out = voice->sing(x, steps, std::exchange(fresh, false));
        if (int(out.size()) != s.chunk) throw std::runtime_error("The voice model gave an unexpected amount of sound.");
        for (float& v : out) v = std::isfinite(v) ? std::clamp(v, -4.0f, 4.0f) : 0.0f;
        Floats spill(size_t(JOIN_MS * MS));                // nobody knows how it would go on, so the end is heard backwards while it fades
        for (size_t i = 0; i < spill.size(); ++i) spill[i] = out[out.size() - 1 - i] * float(std::pow(std::cos(0.5 * std::numbers::pi * double(i) / double(spill.size())), 2));
        keep(k, out, spill);
    }

    void convert(int64_t k) {
        Session& s = *session;
        const int steps = PAST + shape.model_ms / 10;
        const int64_t end = (k + 1) * s.chunk + s.ahead, margin = 2 * 3 * 16, from = end - int64_t(steps) * STEP - margin;
        const Floats x = heard(from, end);
        Floats a, hz_now(static_cast<size_t>(steps));
        const bool first = std::exchange(fresh, false);
        judge_again(s, x.data() + x.size(), end / STEP, first ? steps : std::min(steps, (s.chunk + s.ahead) / STEP + AGAIN), first);
        for (int i = 0; i < steps; ++i) if (const int64_t f = end / STEP - steps + i; f >= 0) hz_now[size_t(i)] = judged[size_t(f % PITCHES)];
        if (written_over(from)) { joiner->forget(); fresh = true; return; }
        to16.clear();
        to16.push(x.data(), x.size(), a);
        a.erase(a.begin(), a.end() - steps * 160);
        Floats out, spill;
        joiner->add(voice->convert(a, hz_now), out, spill);
        out.resize(size_t(s.chunk));
        spill.resize(size_t(JOIN_MS * MS));
        keep(k, out, spill);
    }

    void run() {
        for (;;) {
            std::optional<Loader> asked;
            bool reopen;
            {
                std::lock_guard g(lock);
                if (quit) break;
                asked = std::exchange(want, std::nullopt);
                reopen = std::exchange(renew, false);
                if (asked) settled.store(false);
            }
            if (asked) {
                loader = std::move(*asked);
                if (loader) load();
                else { voice.reset(); drop_session(true); }
            }
            else if (loader && speed != speed_wanted() && state.load() != loading) {
                { std::lock_guard g(lock); if (!want) state.store(loading); }
                load();
            }
            else if (reopen && voice) { drop_session(false); open_session(); }
            else if (voice && session && session->whole(session->pos.load(std::memory_order_acquire)) > next) {
                const int64_t newest = session->whole(session->pos.load(std::memory_order_acquire)) - 1;
                if (newest != next) { if (joiner) joiner->forget(); fresh = true; }        // older ones would be too late anyway
                try { flow ? sing(newest) : convert(newest); }
                catch (const std::exception& e) { failed(e.what()); }
                catch (...) { failed("The voice model stopped working."); }
                next = newest + 1;
                session->done.store(next);
            }
            else {
                { std::lock_guard g(lock); if (!want && !renew) settled.store(true); }
                WaitForSingleObject(wake, 50);
            }
        }
        voice.reset();
        take_away();
    }
};

VoiceStage::VoiceStage(const Params& p) : d_(std::make_unique<Impl>(p)) {}
VoiceStage::~VoiceStage() {
    { std::lock_guard g(d_->lock); d_->quit = true; }
    SetEvent(d_->wake);
    if (d_->worker.joinable()) d_->worker.join();
}

void VoiceStage::choose(Loader l) {
    std::lock_guard g(d_->lock);
    d_->want = std::move(l);
    d_->why.clear();
    d_->settled.store(false);
    d_->state.store(loading);
    d_->chosen.store(true);
    if (!d_->worker.joinable()) d_->worker = std::thread([d = d_.get()] { d->run(); });
    SetEvent(d_->wake);
}
void VoiceStage::clear() {
    std::lock_guard g(d_->lock);
    d_->why.clear();
    d_->state.store(off);
    d_->chosen.store(false);
    if (!d_->worker.joinable()) return;
    d_->want = Loader{};
    d_->settled.store(false);
    SetEvent(d_->wake);
}
VoiceStage::State VoiceStage::state() const { return State(d_->state.load()); }
std::string VoiceStage::error() const { std::lock_guard g(d_->lock); return d_->why; }
int VoiceStage::late_chunks() const { return d_->late.load(); }

void VoiceStage::restart() {
    d_->take_away();
    std::lock_guard g(d_->lock);
    if (!d_->worker.joinable()) return;
    d_->renew = true;
    d_->settled.store(false);
    SetEvent(d_->wake);
}

bool VoiceStage::chosen() const { return d_->chosen.load(); }
float VoiceStage::hz() const { return d_->hz.load(std::memory_order_relaxed); }
float VoiceStage::delay_ms() const { return d_->delay.load(std::memory_order_relaxed); }

void VoiceStage::process(const float* in, int n, Pitch sung_now, float* out) {
    d_->busy.store(true);
    if (Session* s = d_->live.load()) {
        const int64_t start = s->pos.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) {
            const int64_t p = start + i;
            s->heard[size_t(p % RING)].store(in[i], std::memory_order_relaxed);
            if ((p + 1) % STEP == 0) {
                const size_t f = size_t(p / STEP % PITCHES);
                s->pitch[f].store(sung_now.hz, std::memory_order_relaxed);
                s->times[f].store(sung_now.times, std::memory_order_relaxed);
                s->exact[f].store(sung_now.exact, std::memory_order_relaxed);
            }
            out[i] = s->next(p);
        }
        s->pos.store(start + n, std::memory_order_release);
        if (s->whole(start + n) != s->whole(start)) SetEvent(d_->wake);
        s->quiet.store(s->now == Session::silent);
        d_->late.fetch_add(std::exchange(s->late, 0), std::memory_order_relaxed);
        const int64_t sung = s->last_out - int64_t(s->hold_ms * MS);
        const size_t f = size_t((sung / STEP + LAG) % PITCHES);
        d_->hz.store(s->now == Session::silent || sung < 0 ? 0 : s->pitch[f].load(std::memory_order_relaxed) * s->times[f].load(std::memory_order_relaxed), std::memory_order_relaxed);
        d_->delay.store(float(double(s->chunk + s->ahead + s->spare.load(std::memory_order_relaxed)) / MS + s->hold_ms), std::memory_order_relaxed);
    } else {
        std::fill_n(out, n, 0.0f);
        d_->hz.store(0, std::memory_order_relaxed);
    }
    d_->rounds.fetch_add(1);
    d_->busy.store(false);
}

void VoiceStage::settle() {
    const auto waiting = [&] {
        if (!d_->settled.load()) return true;
        d_->busy.store(true);              // so that the session stays while we look at it
        const Session* s = d_->live.load();
        const bool behind = s && d_->state.load() == ready && s->done.load() < s->whole(s->pos.load());
        d_->rounds.fetch_add(1);
        d_->busy.store(false);
        return behind;
    };
    while (waiting()) std::this_thread::yield();
}
