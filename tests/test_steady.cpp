#include <cmath>
#include <functional>
#include <numbers>
#include "check.h"
#include "dsp/pitch.h"
#include "dsp/steady.h"

static void sing(NoteWatch& w, float seconds, const std::function<double(double)>& midi) {
    for (int i = 0; i < int(seconds * 100); ++i) w.push(midi_to_hz(float(midi(i / 100.0))));
}
static SungNote sung(const std::function<double(double)>& midi, float seconds = 3) {
    NoteWatch w;
    sing(w, seconds, midi);
    return w.now();
}
static double wave(double hz, double t, double at = 0) { return std::sin(2 * std::numbers::pi * hz * t + at); }

// The numbers come from running Vocal Coach's analyser on the same pitches.
TEST(steadiness_matches_vocal_coach) {
    SungNote n = sung([](double) { return 57.05; });
    CHECK(n.kind == SungNote::rock_steady);
    CHECK_NEAR(n.held, 2.99, 0.02);
    CHECK_NEAR(n.best, 2.99, 0.02);
    n = sung([](double t) { return 57 + 0.3 * wave(5.5, t); });
    CHECK(n.kind == SungNote::vibrato);
    CHECK_NEAR(n.wobble, 21.087, 0.3);
    n = sung([](double t) { return 57 + 0.22 * wave(1.7, t) + 0.2 * wave(2.3, t, 1); });
    CHECK(n.kind == SungNote::shaky);
    CHECK_NEAR(n.wobble, 16.224, 0.3);
    n = sung([](double t) { return 57 + 0.15 * wave(2.1, t); });
    CHECK(n.kind == SungNote::steady);
    CHECK_NEAR(n.wobble, 10.623, 0.3);
}

TEST(needle_shows_how_far_off_the_note_is) {
    const SungNote n = sung([](double) { return 57.2; }, 1);
    CHECK(n.singing);
    CHECK_NEAR(n.midi, 57.2, 0.01);
}

TEST(needle_is_calm_on_a_wavering_note) {
    NoteWatch w;
    sing(w, 1, [](double) { return 60; });
    float least = 100, most = 0;
    for (int i = 0; i < 100; ++i) {
        w.push(midi_to_hz(60 + 0.3f * float(wave(6, i / 100.0))));
        least = std::min(least, w.now().midi);
        most = std::max(most, w.now().midi);
    }
    CHECK_OP(most - least, <, 0.2);             // the voice moves 0.6
}

TEST(needle_jumps_to_a_new_note_at_once) {
    NoteWatch w;
    sing(w, 1, [](double) { return 60; });
    sing(w, 0.06f, [](double) { return 64; });
    CHECK_NEAR(w.now().midi, 64, 0.05);
}

TEST(one_wrong_reading_does_not_move_the_needle) {
    NoteWatch w;
    sing(w, 1, [](double) { return 60; });
    w.push(midi_to_hz(72));
    w.push(midi_to_hz(60));
    CHECK_NEAR(w.now().midi, 60, 0.05);
    CHECK_OP(w.now().held, >, 0.95);
}

TEST(note_stays_on_show_after_singing) {
    NoteWatch w;
    CHECK(w.now().midi < 0 && !w.now().singing);
    sing(w, 1, [](double) { return 60; });
    for (int i = 0; i < 20; ++i) w.push(0);
    CHECK(w.now().singing);                      // a consonant is not the end
    for (int i = 0; i < 30; ++i) w.push(0);
    CHECK(!w.now().singing);
    CHECK_NEAR(w.now().midi, 60, 0.05);
}

TEST(a_new_note_starts_a_new_hold) {
    NoteWatch w;
    sing(w, 2, [](double) { return 60; });
    sing(w, 1, [](double) { return 64; });
    CHECK_NEAR(w.now().held, 1, 0.05);
    CHECK_NEAR(w.now().best, 2, 0.05);
}
