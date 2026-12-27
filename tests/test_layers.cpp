#include "check.h"
#include "dsp/pitch.h"
#include "signals.h"

namespace {
struct Layered : Params {
    Layered(std::initializer_list<std::pair<P, float>> v) { set(P::layers_on, 1); for (auto& [k, x] : v) set(k, x); }
};
Vec main_of(const Params& p, const Vec& in) { return render(p, in).main; }
// Level of one note and its first overtones, against the sung note's.
float note_db(const Vec& v, float hz) { return band_db(v, hz * 0.985f, hz * 1.015f); }
}

TEST(harmony_notes_in_key) {
    CHECK(harmony_note(60, 0, 0, 2) == 64);          // C -> E
    CHECK(harmony_note(60, 0, 0, -2) == 57);         // C -> A
    CHECK(harmony_note(62, 0, 0, 2) == 65);          // D -> F
    CHECK(harmony_note(62, 0, 0, -2) == 59);         // D -> B
    CHECK(harmony_note(57, 9, 1, 2) == 60);          // A minor: A -> C
    CHECK(harmony_note(60, -1, 0, 2) < 0);           // no key, no harmony
}
TEST(harmony_sings_a_third_in_key) {
    const Vec in = voice(midi_to_hz(60), 1.5f);
    const Vec up = part(left(main_of(Layered{{P::harm_up, 1}, {P::key_root, 0}}, in)), 0.6f, 1.4f);
    const Vec down = part(left(main_of(Layered{{P::harm_down, 1}, {P::key_root, 0}}, in)), 0.6f, 1.4f);
    const Vec dry = part(in, 0.6f, 1.4f);
    CHECK_OP(note_db(up, midi_to_hz(64)) - note_db(dry, midi_to_hz(64)), >=, 20);
    CHECK_OP(note_db(down, midi_to_hz(57)) - note_db(dry, midi_to_hz(57)), >=, 20);
}
TEST(harmony_silent_without_key) {
    const Vec in = voice(midi_to_hz(60), 1.2f);
    const Vec with = main_of(Layered{{P::harm_up, 1}, {P::harm_down, 1}}, in);
    CHECK(with == main_of(Params(), in));
}
TEST(octave_is_one_below) {
    const Vec in = voice(220, 1.5f);
    const Vec out = part(left(main_of(Layered{{P::octave, 1}}, in)), 0.6f, 1.4f);
    CHECK_OP(note_db(out, 110) - note_db(part(in, 0.6f, 1.4f), 110), >=, 30);
    CHECK_NEAR(cents(pitch_hz(out), 110), 0, 10);
}
TEST(doubles_are_wide_and_mono_safe) {
    const Vec in = voice(196, 3);
    const Vec out = main_of(Layered{{P::doubles, 1}}, in);
    const Vec l = part(left(out), 0.5f, 2.9f), r = part(right(out), 0.5f, 2.9f), m = part(mono(out), 0.5f, 2.9f);
    Vec side(l.size());
    for (size_t i = 0; i < l.size(); ++i) side[i] = 0.5f * (l[i] - r[i]);
    CHECK_OP(level_db(side) - level_db(m), >=, -15);
    CHECK_NEAR(level_db(l), level_db(r), 2);
    CHECK_OP(level_db(l) - level_db(m), <, 3);
    CHECK_OP(level_db(m), >=, level_db(in) - 1);
}
TEST(layers_follow_the_tuned_voice) {
    Layered p{{P::octave, 1}, {P::tune_on, 1}, {P::tune_ms, 0}, {P::tune_amount, 1}};
    const Vec out = part(left(main_of(p, voice(220 * std::exp2(40 / 1200.0f), 1.5f))), 0.6f, 1.4f);
    CHECK_NEAR(cents(pitch_hz(out), 110), 0, 10);
}
TEST(layers_rest_when_voice_rests) {
    Layered p{{P::doubles, 1}, {P::harm_up, 1}, {P::harm_down, 1}, {P::octave, 1}, {P::key_root, 0}};
    const Vec out = main_of(p, join({voice(midi_to_hz(60), 1), silence(1)}));
    CHECK_OP(level_db(part(left(out), 1.15f, 1.9f)), <=, -80);
}
TEST(layers_do_not_delay_the_voice) {
    Layered p{{P::doubles, 1}, {P::octave, 1}};
    Chain c(p);
    render(c, voice(200, 0.5f));
    CHECK_OP(c.delay_ms(), <=, 2.5);
}
TEST(layer_switches_do_not_click) {
    Layered p{{P::key_root, 0}};
    Chain c(p);
    const Vec in = sine(261.6f, 4, -20);
    Vec all;
    for (int k = 0; k < 20; ++k) {
        for (P x : {P::doubles, P::harm_up, P::harm_down, P::octave}) p.set(x, float((k >> (int(x) & 1)) & 1));
        const Vec m = left(render(c, Vec(in.begin() + k * 9600, in.begin() + (k + 1) * 9600)).main);
        all.insert(all.end(), m.begin(), m.end());
    }
    CHECK_OP(max_step(all), <=, 1.6f * peak(all) * 2 * 3.14159f * 330 / SR);
}
TEST(all_layers_on_never_clips) {
    Layered p{{P::doubles, 1}, {P::harm_up, 1}, {P::harm_down, 1}, {P::octave, 1}, {P::key_root, 0}, {P::tune_on, 1}, {P::echo_on, 1},
              {P::echo_mix, 1}, {P::reverb_on, 1}, {P::reverb_mix, 1}, {P::input_gain_db, 12}};
    const Vec out = main_of(p, voice([](float t) { return 180 + 60 * std::sin(3 * t); }, 3, -3));
    CHECK(all_finite(out));
    CHECK_OP(peak(out), <=, 1);
}
