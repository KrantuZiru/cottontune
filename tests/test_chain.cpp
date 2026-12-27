#include "check.h"
#include "signals.h"
#include <limits>

static const P ALL_SWITCHES[] = {P::lowcut_on, P::gate_on, P::tune_on, P::eq_on, P::comp_on,
                                 P::deess_on, P::warmth_on, P::layers_on, P::echo_on, P::reverb_on, P::out_gate_on};

TEST(param_names_and_limits) {
    CHECK(param("echo_ms") == P::echo_ms);
    CHECK(!param("nonsense"));
    Params p;
    CHECK_NEAR(p.get(P::monitor_gain_db), -6, 0);
    p.set(P::echo_ms, 99999);
    CHECK_NEAR(p.get(P::echo_ms), 800, 0);
    p.set(P::echo_ms, std::numeric_limits<float>::quiet_NaN());
    CHECK_NEAR(p.get(P::echo_ms), 800, 0);
}

TEST(effects_off_passes_voice) {
    Params p;
    const Vec in = sine(440, 1, -12);
    const Out o = render(p, in);
    CHECK_NEAR(level_db(part(left(o.main), 0.2f, 0.9f)), -12, 0.5);
    CHECK(left(o.main) == right(o.main));
}

TEST(input_gain_applies) {
    Params p;
    p.set(P::input_gain_db, 6);
    CHECK_NEAR(level_db(part(left(render(p, sine(440, 1, -20)).main), 0.2f, 0.9f)), -14, 0.3);
}

TEST(bypass_ignores_effects) {
    Params p;
    for (P s : ALL_SWITCHES) p.set(s, 1);
    p.set(P::comp_amount, 1); p.set(P::warmth_amount, 1); p.set(P::eq_high, 12);
    p.set(P::echo_mix, 1); p.set(P::reverb_mix, 1); p.set(P::doubles, 1); p.set(P::tune_ms, 0); p.set(P::tune_amount, 1);
    p.set(P::bypass, 1);
    const Vec m = part(left(render(p, voice(226, 1)).main), 0.2f, 0.9f);
    CHECK_NEAR(level_db(m), -12, 0.5);
    CHECK_NEAR(cents(pitch_hz(m), 226), 0, 2);
}

TEST(mute_silences_both) {
    Params p;
    p.set(P::monitor_on, 1);
    Chain c(p);
    render(c, sine(440, 0.3f, -12));
    p.set(P::mute, 1);
    const Out o = render(c, sine(440, 0.5f, -12));
    CHECK(peak(part(left(o.main), 0.1f, 0.5f)) == 0);
    CHECK(peak(part(left(o.monitor), 0.1f, 0.5f)) == 0);
}

TEST(monitor_silent_until_on) {
    Params p;
    Chain c(p);
    CHECK(peak(render(c, sine(440, 0.3f, -12)).monitor) == 0);
    p.set(P::monitor_on, 1);
    const Out o = render(c, sine(440, 0.5f, -12));
    const float a = level_db(part(left(o.main), 0.2f, 0.4f)), b = level_db(part(left(o.monitor), 0.2f, 0.4f));
    CHECK_NEAR(b - a, -6, 0.05);
}

TEST(never_clips) {
    Params p;
    p.set(P::input_gain_db, 24);
    p.set(P::monitor_on, 1); p.set(P::monitor_gain_db, 6);
    const Out o = render(p, noise(2, 20));
    CHECK_OP(peak(o.main), <=, 1.0);
    CHECK_OP(peak(o.monitor), <=, 1.0);
    CHECK_OP(level_db(left(o.main)), >, -12);
}

TEST(bad_samples_recover) {
    Params p;
    for (P s : ALL_SWITCHES) p.set(s, 1);
    Chain c(p);
    render(c, sine(440, 0.3f, -12));
    Vec bad = sine(440, 0.02f, -12);
    bad[10] = std::numeric_limits<float>::quiet_NaN();
    bad[500] = std::numeric_limits<float>::infinity();
    CHECK(all_finite(render(c, bad).main));
    const Vec m = part(left(render(c, sine(440, 0.6f, -12)).main), 0.2f, 0.5f);
    CHECK(all_finite(m));
    CHECK_NEAR(level_db(m), -12, 3);
}

TEST(toggle_has_no_click) {
    const float limit = 1.5f * max_step(sine(220, 0.1f, -6));
    for (P which : {P::bypass, P::mute}) {
        Params p;
        Chain c(p);
        render(c, sine(220, 0.3f, -6));
        const Vec in = sine(220, 3, -6);
        Vec all;
        for (int k = 0; k < 90; ++k) {
            p.set(which, float(k & 1));
            const Vec m = left(render(c, Vec(in.begin() + k * 1440, in.begin() + (k + 1) * 1440)).main);
            all.insert(all.end(), m.begin(), m.end());
        }
        CHECK_OP(max_step(all), <=, limit);
    }
}

TEST(block_size_does_not_matter) {
    Params p;
    for (P s : ALL_SWITCHES) p.set(s, 1);
    p.set(P::tune_ms, 0); p.set(P::echo_mix, 0.5f); p.set(P::reverb_mix, 0.5f); p.set(P::doubles, 0.5f); p.set(P::monitor_on, 1);
    const Vec in = voice(233, 0.6f);
    const Out ref = render(p, in, 480);
    for (int block : {1, 7, 5000}) {
        const Out o = render(p, in, block);
        float worst = 0;
        for (size_t i = 0; i < o.main.size(); ++i)
            worst = std::max({worst, std::abs(o.main[i] - ref.main[i]), std::abs(o.monitor[i] - ref.monitor[i])});
        CHECK_OP(worst, <=, 1e-5);
    }
}
