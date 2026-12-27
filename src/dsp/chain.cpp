#include "dsp/chain.h"
#include <utility>
#include "dsp/clean.h"
#include "dsp/finder.h"
#include "dsp/fun.h"
#include "dsp/pitch.h"
#include "dsp/range.h"
#include "dsp/space.h"
#include "voice/stage.h"

namespace {
constexpr int BLOCK = 64;
constexpr float BLOCK_GLIDE = 20.0f / BLOCK;   // 20 ms, for values that move once per block
float on(const Params& p, P s) { return p.on(s) ? 1.0f : 0.0f; }

// EQ, compressor, de-esser and warmth. The lead and each side of the layers have their own.
struct Tone {
    Fade eq_mix{20}, comp_mix{20}, deess_mix{20}, warmth_mix{20};
    Filter low, mid, high;
    Compressor comp;
    DeEsser deess;
    Warmth warmth;
    Glide eq_low{BLOCK_GLIDE}, eq_mid{BLOCK_GLIDE}, eq_high{BLOCK_GLIDE}, comp_amount{BLOCK_GLIDE}, warmth_amount{BLOCK_GLIDE}, deess_amount{20};
    float warmth_set = -1;
    struct { float eq, comp, deess, deess_amount, warmth; } want{};

    void read(const Params& p) {
        want = {on(p, P::eq_on), on(p, P::comp_on), on(p, P::deess_on), p.get(P::deess_amount), on(p, P::warmth_on)};
        low.low_shelf(180, eq_low.next(p.get(P::eq_low)));
        mid.bell(500, 0.8f, eq_mid.next(p.get(P::eq_mid)));
        high.high_shelf(5000, eq_high.next(p.get(P::eq_high)));
        comp.amount(comp_amount.next(p.get(P::comp_amount)));
        if (const float a = warmth_amount.next(p.get(P::warmth_amount)); a != warmth_set) warmth.amount(warmth_set = a);
    }
    float next(float x) {
        x += eq_mix.next(want.eq) * (high(mid(low(x))) - x);
        x += comp_mix.next(want.comp) * (comp.next(x) - x);
        x += deess_mix.next(want.deess) * (deess.next(x, deess_amount.next(want.deess_amount)) - x);
        return warmth.next(x, warmth_mix.next(want.warmth));
    }
};

// Extra voices made from the lead: two doubles, a third above, a third below, and an octave below.
class Layers {
public:
    void read(const Params& p, bool allow, float hz, float lead_ratio, float size, float note, bool lead_is_late) {
        const int root = int(p.get(P::key_root)), minor = int(p.get(P::key_minor));
        const bool on = allow && p.on(P::layers_on);
        lead_late_ = lead_is_late ? 1.0f : 0.0f;
        hz_ = hz;
        size_ = size;
        running_ = false;
        for (int i = 0; i < N; ++i) {
            One& v = voices_[size_t(i)];
            const Kind& k = KINDS[i];
            const float amount = on && !(k.steps && root < 0) ? p.get(k.amount) : 0;
            v.runs = amount > 0 || v.gain.value() > 0;
            v.warm = v.runs ? std::min(v.warm + BLOCK, 2 * PitchShifter::DELAY) : 0;
            v.target = v.warm >= 2 * PitchShifter::DELAY && (hz > 0 || !k.sings) ? amount : 0;    // breath stays with the lead
            if (k.steps && root >= 0 && note >= 0) v.interval = harmony_note(note, root, minor, k.steps) - note;
            v.ratio = lead_ratio * std::exp2((k.steps ? v.interval : k.semitones) / 12);
            running_ |= v.runs;
        }
        if (running_) for (Tone& t : tone_) t.read(p);
    }
    bool running() const { return running_; }
    void add(const float* x, int n, float* l, float* r) {
        float left[BLOCK] = {}, right[BLOCK] = {}, y[BLOCK] = {};
        for (int i = 0; i < N; ++i) {
            One& v = voices_[size_t(i)];
            if (!v.runs) continue;
            const Kind& k = KINDS[i];
            v.shifter.process(x, y, n, hz_, v.ratio, size_);
            Fade late = late_;
            for (int j = 0; j < n; ++j) {
                float s = y[j];
                if (k.late_ms > 0) {                       // with autotune the lead is late too, so wait a little longer
                    v.line[size_t(v.at)] = s;
                    const float far = v.line[size_t((v.at - int(k.late_ms * 48)) & (LINE - 1))];
                    const float near = v.line[size_t((v.at - int((k.late_ms - 14) * 48)) & (LINE - 1))];
                    v.at = (v.at + 1) & (LINE - 1);
                    s = near + late.next(lead_late_) * (far - near);
                }
                s *= v.gain.next(v.target) * k.level;
                left[j] += s * k.left;
                right[j] += s * k.right;
            }
        }
        for (int j = 0; j < n; ++j) {
            late_.next(lead_late_);
            l[j] += tone_[0].next(left[j]);
            r[j] += tone_[1].next(right[j]);
        }
    }
private:
    struct Kind { P amount; int steps; float semitones, late_ms, level, left, right; bool sings; };
    static constexpr int N = 5, LINE = 2048;
    static constexpr Kind KINDS[N] = {
        {P::doubles, 0, -0.09f, 14, 0.7f, 0.97f, 0.23f, false}, {P::doubles, 0, 0.07f, 22, 0.7f, 0.23f, 0.97f, false},
        {P::harm_up, 2, 0, 0, 0.7f, 0.5f, 0.87f, true},         {P::harm_down, -2, 0, 0, 0.7f, 0.87f, 0.5f, true},
        {P::octave, 0, -12, 0, 0.7f, 0.71f, 0.71f, true}};
    struct One {
        PitchShifter shifter;
        Fade gain{30};
        std::array<float, LINE> line{};
        float target = 0, ratio = 1, interval = 0;
        int warm = 0, at = 0;
        bool runs = false;
    };
    std::array<One, N> voices_;
    Tone tone_[2];
    Fade late_{20};
    float hz_ = 0, size_ = 1, lead_late_ = 0;
    bool running_ = false;
};

// One run through every effect. The cable has one; "Hear myself" on low delay has its own.
struct Path {
    Fade bypass{20}, lowcut_mix{20}, gate_mix{20}, out_gate_mix{20};
    Filter lowcut;
    Gate gate;
    Tone tone;
    Layers layers;
    PitchDetector detector;
    Tuner tuner;
    PitchShifter shifter;
    Fade tune_mix{20};
    Glide shift_keys{BLOCK_GLIDE}, shift_size{BLOCK_GLIDE};
    float size = 1;
    Phone phone;
    Wobble wobble;
    VoiceStage* voice = nullptr;     // changes the voice, on the way to the cable only
    Fade voice_mix{20};
    VoiceFinder finder;
    Fade only_mix{20};
    bool voiced = false, tunes_voice = false;
    float voice_note = -1;
    float hz = 0, ratio = 1;
    int warm = 0;                    // samples the shifter has heard since it was switched on
    Echo echo;
    Reverb reverb;
    Gate out_gate{0.35f, 0.0001f, 0};         // slow, so echo and reverb fade away instead of stopping
    Limiter limiter;
    // settings that move the sound are followed smoothly, one step per block
    Glide lowcut_hz{BLOCK_GLIDE}, reverb_size{BLOCK_GLIDE};
    bool tuning = false;
    float tune_target = 0, pitch_up = 1;
    RangeFollower range;
    bool ranging = false;
    std::atomic<float> shift{0};     // keys
    struct { float bypass, lowcut, gate, gate_db, echo_ms, echo_repeat, echo_mix, reverb_mix, out_gate, out_gate_db, voice_only; } want{};

    // `full` is off for the low-delay path, which has no autotune or layers
    void read(const Params& p, bool full) {
        voiced = voice && voice->chosen();
        const bool robot = full && p.on(P::robot_on), shifted = full && p.on(P::shift_on);
        const bool wants_tune = full && p.on(P::tune_on);
        const bool tune = (wants_tune || robot || shifted) && !voiced;       // a new voice is made at the right pitch
        tunes_voice = wants_tune || robot;
        tuning = tune || tune_mix.value() > 0;
        if (tuning || voiced || layers.running()) {
            hz = detector.hz();
            if (voiced) move_voice(p);
            ratio = tuner.next(voiced && ranging ? hz * pitch_up : hz, BLOCK, p.get(P::tune_ms), wants_tune ? p.get(P::tune_amount) : 0, int(p.get(P::key_root)), int(p.get(P::key_minor)));
            if (robot && hz > 0) ratio = midi_to_hz(p.get(P::robot_note)) / (voiced ? hz * pitch_up : hz);
            const float keys = shift_keys.next(shifted ? p.get(P::shift_keys) : 0), wide = shift_size.next(shifted ? p.get(P::shift_size) : 0);
            if (keys != 0) ratio *= std::exp2(keys / 12);
            size = std::abs(wide) < 0.01f ? 1 : std::exp2(wide / 12);
        }
        phone.read(p);
        wobble.read(p);
        warm = tuning ? std::min(warm + BLOCK, 2 * PitchShifter::DELAY) : 0;
        tune_target = tune && warm >= 2 * PitchShifter::DELAY ? 1.0f : 0.0f;
        if (voiced) {
            const float sung = voice->hz();
            voice_note = sung > 0 ? target_note(hz_to_midi(sung), int(p.get(P::key_root)), int(p.get(P::key_minor)), voice_note) : -1;
            layers.read(p, full, sung, 1, 1, voice_note, false);
        }
        else layers.read(p, full, hz, ratio, size, tuner.note(), tune_target > 0);
        tone.read(p);
        want = {on(p, P::bypass), on(p, P::lowcut_on), on(p, P::gate_on), p.get(P::gate_db),
                p.get(P::echo_ms), p.get(P::echo_repeat), on(p, P::echo_on) * p.get(P::echo_mix), on(p, P::reverb_on) * p.get(P::reverb_mix),
                on(p, P::out_gate_on), p.get(P::out_gate_db), on(p, P::voice_only)};
        reverb.size(reverb_size.next(p.get(P::reverb_size)));
        lowcut.lowcut(lowcut_hz.next(p.get(P::lowcut_hz)));
    }

    void move_voice(const Params& p) {
        float up = p.get(P::voice_pitch);
        if (const bool was = std::exchange(ranging, p.on(P::voice_range)); ranging) {
            if (!was) range = RangeFollower(up);
            up = range.next(hz, BLOCK, p.get(P::voice_low), p.get(P::voice_high));
        }
        pitch_up = std::exp2(up / 12);
        shift.store(ranging ? range.shift() : up, std::memory_order_relaxed);
    }
    float cut_rumble(float x) { return x + lowcut_mix.next(want.lowcut) * (lowcut(x) - x); }
    float gated(float x) { return x + gate_mix.next(want.gate) * (gate.next(x, want.gate_db) - x); }

    void process(const float* x, int n, float* lr, bool listen) {
        const float dry_target = want.bypass;
        float mic[BLOCK], v0[BLOCK] = {}, tuned[BLOCK], sides[2][BLOCK] = {};
        for (int i = 0; i < n; ++i) v0[i] = gated(mic[i] = cut_rumble(x[i]));
        if (listen) detector.process(v0, n);
        if (voiced || voice_mix.value() > 0) {
            float changed[BLOCK], sung[BLOCK];
            finder.process(mic, n, detector.hz(), voice->delay_ms(), sung);
            voice->process(v0, n, {hz, ratio * pitch_up, tunes_voice}, changed);
            for (int i = 0; i < n; ++i) changed[i] *= 1 + only_mix.next(want.voice_only) * (sung[i] - 1);
            for (int i = 0; i < n; ++i) v0[i] += voice_mix.next(voiced ? 1.0f : 0.0f) * (changed[i] - v0[i]);
        }
        if (layers.running()) layers.add(v0, n, sides[0], sides[1]);
        if (tuning) {
            shifter.process(v0, tuned, n, hz, ratio, size);
            for (int i = 0; i < n; ++i) v0[i] += tune_mix.next(tune_target) * (tuned[i] - v0[i]);
        }
        for (int i = 0; i < n; ++i) {
            const float v = tone.next(v0[i]);
            float l = v + sides[0][i], r = v + sides[1][i];
            phone.next(l, r);
            wobble.next(l, r);
            echo.next(l, r, want.echo_ms, want.echo_repeat, want.echo_mix);
            reverb.next(l, r, want.reverb_mix);
            const float quiet = 1 + out_gate_mix.next(want.out_gate) * (out_gate.gain(std::max(std::abs(l), std::abs(r)), want.out_gate_db) - 1);
            l *= quiet;                                  // both sides alike, so nothing moves across
            r *= quiet;
            const float dry = bypass.next(dry_target);
            l += dry * (x[i] - l);
            r += dry * (x[i] - r);
            limiter.process(l, r);
            lr[2 * i] = l;
            lr[2 * i + 1] = r;
        }
    }
};
}

struct Chain::Impl {
    const Params& p;
    Path main, low;                  // low: "Hear myself" on low delay
    Fade use_low{20};
    bool low_runs = false;
    int low_settling = 0;
    float low_target = 0;
    Glide in_gain{20}, monitor_gain{20};
    Fade mute{20, 1}, monitor{20};
    float gain_target = 1, monitor_target = 1;
    int at = 0;   // position inside the current 64-sample block

    Impl(const Params& params, VoiceStage* voice) : p(params) {
        main.voice = voice;
        if (voice && voice->chosen()) main.voice_mix = Fade{20, 1};      // the real voice isn't heard even once
    }

    void run(const float* in, int n, float* out, float* mon) {
        if (at == 0) {
            gain_target = db_to_gain(p.get(P::input_gain_db));
            monitor_target = db_to_gain(p.get(P::monitor_gain_db));
            open = p.on(P::mute) ? 0.0f : 1.0f;
            listening = p.on(P::monitor_on) ? 1.0f : 0.0f;
            main.read(p, true);
            low_target = p.on(P::monitor_low_delay) ? 1.0f : 0.0f;
            const bool ran = low_runs;
            low_runs = (low_target > 0 || use_low.value() > 0) && (listening > 0 || monitor.value() > 0);
            if (low_runs) low.read(p, false);
            const auto empty_low = [&] { low.echo.clear(); low.reverb.clear(); };
            if (low_runs && !ran) { empty_low(); low_settling = 16; }    // 21 ms for old sound to leave the filters
            if (low_settling > 0) {
                if (--low_settling == 0) empty_low();                    // and what they let out into these
                if (use_low.value() == 0) low_target = 0;
                else if (monitor.value() == 0) listening = 0;
            }
            delay.store((main.voiced ? main.voice->delay_ms() : 0) + ((main.tune_target > 0 ? PitchShifter::DELAY : 0) + Limiter::DELAY + Warmth::DELAY) * 1000 / RATE, std::memory_order_relaxed);
            low_delay.store((Limiter::DELAY + Warmth::DELAY) * 1000 / RATE, std::memory_order_relaxed);
        }
        float x[BLOCK];
        for (int i = 0; i < n; ++i) {
            const float s = std::isfinite(in[i]) ? std::clamp(in[i], -16.0f, 16.0f) : 0.0f;
            x[i] = s * in_gain.next(gain_target);
        }
        main.process(x, n, out, true);
        float quick[2 * BLOCK];
        if (low_runs) low.process(x, n, quick, false);
        for (int i = 0; i < n; ++i) {
            const float m = mute.next(open);
            const float g = m * monitor.next(listening) * monitor_gain.next(monitor_target);
            const float q = low_runs ? use_low.next(low_target) : use_low.value();
            for (int c = 0; c < 2; ++c) {
                const float v = out[2 * i + c];
                const float heard = low_runs ? v + q * (quick[2 * i + c] - v) : v;
                out[2 * i + c] = v * m;
                mon[2 * i + c] = std::clamp(heard * g, -1.0f, 1.0f);
            }
        }
        at = (at + n) % BLOCK;
    }
    float open = 1, listening = 0;
    std::atomic<float> delay{(Limiter::DELAY + Warmth::DELAY) * 1000 / RATE}, low_delay{0};
};

Chain::Chain(const Params& p, VoiceStage* voice) : d_(std::make_unique<Impl>(p, voice)) {}
Chain::~Chain() = default;

void Chain::process(const float* in, int n, float* main_lr, float* monitor_lr) {
    while (n > 0) {
        const int k = std::min(n, BLOCK - d_->at);
        d_->run(in, k, main_lr, monitor_lr);
        in += k; main_lr += 2 * k; monitor_lr += 2 * k; n -= k;
    }
}

float Chain::sung_hz() const { return d_->main.detector.hz(); }
float Chain::tuned_hz() const {
    const Path& m = d_->main;
    const float sung = m.detector.hz();
    if (m.want.bypass > 0) return sung;
    return m.voiced ? sung * m.ratio * m.pitch_up : m.tune_target > 0 ? sung * m.ratio : sung;
}
float Chain::voice_shift() const { return d_->main.shift.load(std::memory_order_relaxed); }
float Chain::delay_ms() const { return d_->delay.load(std::memory_order_relaxed); }
float Chain::monitor_delay_ms() const { return d_->p.on(P::monitor_low_delay) ? d_->low_delay.load(std::memory_order_relaxed) : delay_ms(); }
