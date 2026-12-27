#include "check.h"
#include "dsp/pitch.h"
#include "signals.h"

namespace {
struct Hard : Params {                                   // instant, full autotune
    Hard(int root = -1, int minor = 0) { set(P::tune_on, 1); set(P::tune_ms, 0); set(P::tune_amount, 1); set(P::key_root, float(root)); set(P::key_minor, float(minor)); }
};
Vec tuned(const Params& p, const Vec& in) { return left(render(p, in).main); }

std::vector<float> track(const Vec& v, float from, float to, float window = 0.045f, float hop = 0.01f) {
    std::vector<float> r;
    for (float t = from; t + window < to; t += hop) r.push_back(pitch_hz(part(v, t, t + window)));
    return r;
}
float depth(const std::vector<float>& hz) {              // size of a vibrato, in cents
    std::vector<float> s = hz;
    std::sort(s.begin(), s.end());
    return cents(s[s.size() * 95 / 100], s[s.size() * 5 / 100]);
}
int lag_between(const Vec& a, const Vec& b, int most) {  // how many samples b comes after a
    int best = 0;
    double top = -1e9;
    for (int l = 0; l < most; ++l) {
        double c = 0;
        for (size_t i = 0; i + size_t(l) < b.size() && i < a.size(); ++i) c += double(a[i]) * b[i + size_t(l)];
        if (c > top) { top = c; best = l; }
    }
    return best;
}
Vec shift(const Vec& in, float hz, float ratio) {
    PitchShifter s;
    Vec out(in.size());
    for (size_t i = 0; i < in.size(); i += 64) s.process(&in[i], &out[i], int(std::min<size_t>(64, in.size() - i)), hz, ratio);
    return out;
}
float middle_of(const Vec& v, float lo, float hi) {      // energy-weighted centre of a band
    double e = 0, m = 0;
    for (float f = lo; f < hi; f += 25) { const double p = std::pow(10, band_db(v, f, f + 25) / 10); e += p; m += p * (f + 12.5); }
    return float(m / e);
}
}

TEST(detector_follows_a_voice) {
    for (float hz : {75.0f, 82.4f, 110.0f, 196.3f, 261.6f, 440.0f, 700.0f, 1046.5f, 1150.0f}) {
        PitchDetector d;
        const Vec v = voice(hz, 0.5f);
        float last = 0;
        for (size_t i = 0; i + 64 <= v.size(); i += 64) last = d.process(&v[i], 64);
        CHECK_NEAR(last > 0 ? cents(last, hz) : 9999, 0, 4);
    }
}
TEST(detector_ignores_breath_and_silence) {
    PitchDetector d;
    const Vec v = noise(3, -20);
    int heard = 0, looks = 0;
    for (size_t i = 0; i + 240 <= v.size(); i += 240, ++looks) heard += d.process(&v[i], 240) > 0;
    CHECK_OP(heard, <=, looks / 50);
    const Vec s = silence(0.1f);
    d.process(s.data(), int(s.size()));
    CHECK(d.hz() == 0);
}

TEST(target_notes) {
    CHECK(target_note(60.4f, -1, 0, -1) == 60);
    CHECK(target_note(61.0f, 0, 0, -1) != 61);           // no C sharp in C major
    CHECK(target_note(63.4f, 0, 1, -1) == 63);           // E flat is in C minor
    CHECK(target_note(63.4f, 0, 0, -1) == 64);
    CHECK(target_note(60.6f, -1, 0, 60) == 60);          // only just past halfway: stay
    CHECK(target_note(60.75f, -1, 0, 60) == 61);
    CHECK(target_note(66.0f, -1, 0, 60) == 66);          // a real leap is followed at once
    CHECK(target_note(61.0f, 0, 0, 61) != 61);           // key changed under a held note
}

TEST(lands_on_note) {
    const float hz = 220 * std::exp2(40 / 1200.0f);
    CHECK_NEAR(cents(pitch_hz(part(tuned(Hard(), voice(hz, 1.5f)), 0.5f, 1.4f)), 220), 0, 10);
}
TEST(lands_on_note_across_range) {
    for (float note : {82.41f, 130.81f, 440.0f, 1046.5f})
        for (float off : {-40.0f, 40.0f}) {
            const Vec out = part(tuned(Hard(), voice(note * std::exp2(off / 1200), 1.5f)), 0.5f, 1.4f);
            CHECK_NEAR(cents(pitch_hz(out), note), 0, 10);
            CHECK_NEAR(level_db(out), -12, 2);
        }
}
TEST(tune_sounds_clean) {
    // after tuning, energy between the harmonics stays far below the voice
    const Vec out = part(tuned(Hard(), voice(220 * std::exp2(35 / 1200.0f), 2)), 0.5f, 1.9f);
    float between = -200;
    for (int k = 1; k < 10; ++k) between = std::max(between, band_db(out, 220 * (float(k) + 0.35f), 220 * (float(k) + 0.65f)));
    CHECK_OP(between - level_db(out), <=, -35);
}
TEST(key_is_respected) {
    const float hz = midi_to_hz(54 - 0.30f);
    const float got = hz_to_midi(pitch_hz(part(tuned(Hard(0, 0), voice(hz, 1.5f)), 0.5f, 1.4f)));
    CHECK(std::abs(got - 53) < 0.1f || std::abs(got - 55) < 0.1f);
}
TEST(slow_tune_keeps_vibrato) {
    const Vec in = voice([](float t) { return 220 * std::exp2(40 * std::sin(2 * 3.14159f * 5.5f * t) / 1200); }, 2.5f);
    Hard p;
    p.set(P::tune_ms, 250);
    const float before = depth(track(in, 1, 2.3f)), after = depth(track(tuned(p, in), 1, 2.3f));
    CHECK_OP(after, >=, 0.6 * before);
    p.set(P::tune_ms, 0);
    CHECK_OP(depth(track(tuned(p, in), 1, 2.3f)), <=, 0.35 * before);    // and fast tuning flattens it
}
TEST(no_flutter_between_notes) {
    const Vec in = voice([](float t) { return midi_to_hz(57.5f + 0.10f * std::sin(2 * 3.14159f * 6 * t)); }, 4);
    int changes = 0;
    float last = 0;
    for (float hz : track(tuned(Hard(), in), 0.5f, 3.9f)) {
        const float note = std::round(hz_to_midi(hz));
        if (last && note != last) ++changes;
        last = note;
    }
    CHECK_OP(changes, <=, 3);
}
TEST(voice_character_kept) {
    const Vec in = voice(150, 2);
    for (float semis : {3.0f, -3.0f}) {
        const Vec out = part(shift(in, 150, std::exp2(semis / 12)), 0.5f, 1.9f);
        CHECK_NEAR(cents(pitch_hz(out), 150), semis * 100, 5);
        CHECK_NEAR(middle_of(out, 500, 950) / middle_of(in, 500, 950), 1, 0.08);
        CHECK_NEAR(middle_of(out, 2200, 3000) / middle_of(in, 2200, 3000), 1, 0.08);
        CHECK_NEAR(level_db(out), -12, 2.5);
    }
}
TEST(breath_passes_unshifted) {
    const Vec in = noise(3, -20);
    const Vec out = tuned(Hard(), in);
    for (float f : {200.0f, 500.0f, 1500.0f, 4000.0f, 9000.0f})
        CHECK_NEAR(band_db(part(out, 0.5f, 2.9f), f, f * 1.5f), band_db(part(in, 0.5f, 2.9f), f, f * 1.5f), 2);
}
TEST(delay_budget) {
    Hard p;
    const Vec in = noise(1.2f, -20);
    Chain c(p);
    const Vec out = left(render(c, in).main);
    const int lag = lag_between(part(in, 0.6f, 0.9f), part(out, 0.6f, 1.1f), 4000);
    CHECK_OP(c.delay_ms(), <=, 35);
    CHECK_NEAR(float(lag) * 1000 / SR, c.delay_ms(), 0.5);
    p.set(P::tune_on, 0);
    render(c, silence(0.2f));
    CHECK_OP(c.delay_ms(), <=, 2.5);
}
TEST(starting_and_stopping_a_note_has_no_click) {
    Vec in;
    for (int k = 0; k < 6; ++k) {
        Vec note = voice(200 + 37 * float(k), 0.35f);
        for (size_t i = 0; i < 480; ++i) { note[i] *= float(i) / 480; note[note.size() - 1 - i] *= float(i) / 480; }
        in = join({in, note, silence(0.13f)});
    }
    const Vec out = tuned(Hard(), in);
    CHECK_OP(max_step(out), <=, 1.6f * max_step(in));
}
TEST(tune_switch_has_no_click) {
    Hard p;
    Chain c(p);
    const Vec in = sine(233, 4, -12);
    Vec all;
    for (int k = 0; k < 20; ++k) {
        p.set(P::tune_on, float(k & 1));
        const Vec m = left(render(c, Vec(in.begin() + k * 9600, in.begin() + (k + 1) * 9600)).main);
        all.insert(all.end(), m.begin(), m.end());
    }
    CHECK_OP(max_step(all), <=, 1.6f * max_step(in));
}
TEST(low_delay_only_changes_monitor) {
    const float hz = 220 * std::exp2(40 / 1200.0f);
    const Vec in = join({voice(hz, 1.2f), noise(1.2f, -20)});
    Hard p;
    p.set(P::monitor_on, 1); p.set(P::monitor_gain_db, 0);
    const Out full = render(p, in);
    p.set(P::monitor_low_delay, 1);
    Chain c(p);
    const Out low = render(c, in);
    CHECK(low.main == full.main);
    CHECK_NEAR(cents(pitch_hz(part(left(low.monitor), 0.5f, 1.1f)), hz), 0, 3);
    CHECK_NEAR(cents(pitch_hz(part(left(low.main), 0.5f, 1.1f)), 220), 0, 10);
    const int lag = lag_between(part(left(low.monitor), 1.6f, 1.9f), part(left(low.main), 1.6f, 2.1f), 4000);
    CHECK_OP(float(lag) * 1000 / SR, >=, 15);
    CHECK_NEAR(c.delay_ms() - c.monitor_delay_ms(), float(lag) * 1000 / SR, 0.5);
}
TEST(low_delay_off_monitor_matches_main) {
    Hard p;
    p.set(P::monitor_on, 1); p.set(P::monitor_gain_db, 0);
    const Out o = render(p, voice(226, 1));
    CHECK(part(left(o.main), 0.5f, 0.9f) == part(left(o.monitor), 0.5f, 0.9f));
}
