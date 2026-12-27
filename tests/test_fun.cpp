// Deeper and higher, robot, phone line and wobble.
#include "check.h"
#include "dsp/pitch.h"
#include "signals.h"
#include "fake_voice.h"

namespace {
struct With : Params {
    With(std::initializer_list<std::pair<P, float>> v) { for (auto& [k, x] : v) set(k, x); }
};
Vec main_of(const Params& p, const Vec& in) { return left(render(p, in).main); }
float middle_of(const Vec& v, float lo, float hi) {      // energy-weighted centre of a band
    double e = 0, m = 0;
    for (float f = lo; f < hi; f += 25) { const double p = std::pow(10, band_db(v, f, f + 25) / 10); e += p; m += p * (f + 12.5); }
    return float(m / e);
}
const std::initializer_list<P> SWITCHES = {P::shift_on, P::robot_on, P::phone_on, P::wobble_on};
}

TEST(fun_effects_off_change_nothing) {
    const Vec in = voice(220, 1);
    With p{{P::shift_keys, 7}, {P::shift_size, 7}, {P::robot_note, 50}, {P::phone_low, 900}, {P::wobble_ms, 5}};
    CHECK(render(p, in).main == render(Params(), in).main);
}
TEST(deeper_and_higher_move_the_pitch) {
    const Vec in = voice(220, 1.5f);
    for (float keys : {-7.0f, -3.0f, 5.0f, 12.0f}) {
        const Vec out = part(main_of(With{{P::shift_on, 1}, {P::shift_keys, keys}}, in), 0.6f, 1.4f);
        CHECK_NEAR(cents(pitch_hz(out), 220 * std::exp2(keys / 12)), 0, 8);
    }
}
TEST(deeper_and_higher_are_about_as_loud) {
    for (float keys : {-12.0f, -7.0f, 7.0f, 12.0f}) {
        float change = 0;                                // a vowel sings some notes louder than others, so several
        for (float hz : {130.0f, 160.0f, 220.0f, 280.0f, 330.0f}) {
            const Vec in = voice(hz, 1.2f);
            change += level_db(part(main_of(With{{P::shift_on, 1}, {P::shift_keys, keys}}, in), 0.6f, 1.1f)) - level_db(part(in, 0.6f, 1.1f));
        }
        CHECK_NEAR(change / 5, 0, 5);
    }
}
TEST(size_moves_the_vowel_and_not_the_pitch) {
    const Vec in = voice(130, 1.5f);
    const float was = middle_of(part(main_of(With{{P::shift_on, 1}}, in), 0.6f, 1.4f), 300, 3000);
    float before = 0;
    for (float size : {-7.0f, 0.0f, 7.0f}) {
        const Vec out = part(main_of(With{{P::shift_on, 1}, {P::shift_size, size}}, in), 0.6f, 1.4f);
        CHECK_NEAR(cents(pitch_hz(out), 130), 0, 8);
        const float now = middle_of(out, 300, 3000);
        CHECK_OP(now, >, before);
        before = now;
        if (size != 0) CHECK_OP(std::abs(std::log2(now / was)), >, 0.15);
    }
}
TEST(autotune_and_shift_work_together) {
    With p{{P::shift_on, 1}, {P::shift_keys, 12}, {P::tune_on, 1}, {P::tune_ms, 0}, {P::tune_amount, 1}};
    const Vec out = part(main_of(p, voice(226, 1.5f)), 0.6f, 1.4f);      // 47 cents above A3
    CHECK_NEAR(cents(pitch_hz(out), 440), 0, 8);
}
TEST(robot_holds_one_note) {
    const Vec in = voice([](float t) { return 200 + 60 * std::sin(4 * t); }, 3);
    const Vec out = main_of(With{{P::robot_on, 1}, {P::robot_note, 48}}, in);
    for (float t = 0.6f; t < 2.8f; t += 0.3f) CHECK_NEAR(cents(pitch_hz(part(out, t, t + 0.08f)), midi_to_hz(48)), 0, 25);
}
TEST(phone_line_keeps_only_the_middle) {
    With p{{P::phone_on, 1}, {P::phone_low, 400}, {P::phone_high, 3000}, {P::phone_crunch, 0}};
    const Vec in = noise(1.5f, -20), out = main_of(p, in);
    const auto change = [&](float lo, float hi) { return band_db(part(out, 0.5f, 1.4f), lo, hi) - band_db(part(in, 0.5f, 1.4f), lo, hi); };
    CHECK_NEAR(change(900, 1500), 0, 1.5);
    CHECK_OP(change(60, 130), <, -25);
    CHECK_OP(change(9000, 12000), <, -30);
}
TEST(crunch_adds_harmonics_and_keeps_the_level) {
    const Vec in = sine(700, 1, -18);
    const Vec clean = part(main_of(With{{P::phone_on, 1}, {P::phone_crunch, 0}}, in), 0.4f, 0.9f);
    const Vec rough = part(main_of(With{{P::phone_on, 1}, {P::phone_crunch, 1}}, in), 0.4f, 0.9f);
    CHECK_OP(band_db(rough, 2050, 2150) - band_db(clean, 2050, 2150), >, 25);
    CHECK_NEAR(level_db(rough), level_db(clean), 4);
}
TEST(wobble_moves_the_pitch_up_and_down) {
    const Vec out = main_of(With{{P::wobble_on, 1}, {P::wobble_ms, 6}, {P::wobble_hz, 1.5f}}, sine(440, 4, -12));
    float low = 9999, high = 0;
    for (float t = 1; t < 3.8f; t += 0.04f) { const float hz = pitch_hz(part(out, t, t + 0.05f)); low = std::min(low, hz); high = std::max(high, hz); }
    CHECK_NEAR(cents(high, 440), 48, 12);
    CHECK_NEAR(cents(low, 440), -48, 12);
}
TEST(switching_fun_effects_has_no_click) {
    for (P which : SWITCHES) {
        Params p;
        for (auto [k, v] : {std::pair{P::shift_keys, 5.0f}, {P::shift_size, 4.0f}, {P::robot_note, 57.0f}, {P::wobble_ms, 6.0f}, {P::phone_crunch, 0.5f}}) p.set(k, v);
        Chain c(p);
        const Vec in = sine(220, 6, -12);
        Vec all;
        for (int k = 0; k < 20; ++k) {
            p.set(which, float(k & 1));
            const Vec m = left(render(c, Vec(in.begin() + k * 14400, in.begin() + (k + 1) * 14400)).main);
            all.insert(all.end(), m.begin(), m.end());
        }
        CHECK_OP(max_step(all), <=, 2.2f * max_step(in));
    }
}
TEST(shift_adds_its_delay_to_the_readout) {
    Params p;
    Chain c(p);
    render(c, voice(220, 0.5f));
    const float plain = c.delay_ms();
    p.set(P::shift_on, 1);
    render(c, voice(220, 0.5f));
    CHECK_NEAR(c.delay_ms() - plain, 32, 0.1);
}

TEST(a_new_voice_gets_deeper_higher_and_robot_too) {
    for (auto [on, value, want] : {std::tuple{P::shift_on, P::shift_keys, 400.0f}, {P::robot_on, P::robot_note, midi_to_hz(60)}}) {
        Params p;
        p.set(on, 1);
        p.set(value, on == P::shift_on ? 12 : 60);
        auto c = std::make_shared<VoiceKnobs>();
        VoiceStage stage(p);
        stage.choose(loads(c));
        Chain chain(p, &stage);
        CHECK(wait_for(stage, VoiceStage::ready));
        const Vec in = voice(200, 2);
        for (size_t i = 0; i + 480 <= in.size(); i += 480) { render(chain, Vec(in.begin() + long(i), in.begin() + long(i) + 480)); stage.settle(); }
        CHECK_NEAR(cents(c->middle_hz, want), 0, 30);
    }
}
