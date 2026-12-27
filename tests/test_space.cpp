#include "check.h"
#include "signals.h"
#include <chrono>

struct With : Params {
    With(std::initializer_list<std::pair<P, float>> v) { for (auto& [k, x] : v) set(k, x); }
};
static float loudest_at(const Vec& v) {
    size_t at = 0;
    for (size_t i = 0; i < v.size(); ++i) if (std::abs(v[i]) > std::abs(v[at])) at = i;
    return float(at) / SR;
}

TEST(echo_time) {
    for (float ms : {50.0f, 300.0f, 800.0f}) {
        With p{{P::echo_on, 1}, {P::echo_ms, ms}, {P::echo_mix, 1}, {P::echo_repeat, 0}};
        Vec in = silence(2);
        in[24000] = 0.5f;
        const Vec out = left(render(p, in).main);
        const float dry = loudest_at(part(out, 0, 0.5f + 0.03f));
        const float wet = loudest_at(part(out, 0.5f + 0.03f, 2)) + 0.53f;
        CHECK_NEAR((wet - dry) * 1000, ms, 1);
    }
}

TEST(echo_repeats_fade) {
    With p{{P::echo_on, 1}, {P::echo_ms, 300}, {P::echo_mix, 1}, {P::echo_repeat, 0.3f}};
    const Vec out = left(render(p, join({silence(0.5f), sine(500, 0.1f, -12), silence(1.5f)})).main);
    float before = 0;
    for (int k = 1; k <= 3; ++k) {
        const float now = level_db(part(out, 0.52f + 0.3f * float(k), 0.58f + 0.3f * float(k)));
        if (k > 1) CHECK_NEAR(std::pow(10, (now - before) / 20), 0.3, 0.03);
        else CHECK_NEAR(now, -12, 0.5);
        before = now;
    }
}

TEST(changing_echo_time_has_no_click) {
    With p{{P::echo_on, 1}, {P::echo_mix, 0.8f}, {P::echo_repeat, 0.3f}};
    Chain c(p);
    const Vec in = sine(220, 4, -20);
    Vec all;
    for (int k = 0; k < 40; ++k) {
        p.set(P::echo_ms, float(60 + 37 * (k % 11)));
        const Vec m = left(render(c, Vec(in.begin() + k * 4800, in.begin() + (k + 1) * 4800)).main);
        all.insert(all.end(), m.begin(), m.end());
    }
    CHECK_OP(max_step(all), <=, 1.5f * peak(all) * 2 * 3.14159f * 220 / SR);
}

static float t60(float size) {
    With p{{P::reverb_on, 1}, {P::reverb_mix, 1}, {P::reverb_size, size}};
    const Vec out = left(render(p, join({noise(1.5f, -20), silence(4)})).main);
    const float span = size > 0.5f ? 1.0f : 0.25f;                 // slope of the tail, stretched to 60 dB
    const float a = level_db(part(out, 1.60f, 1.70f)), b = level_db(part(out, 1.60f + span, 1.70f + span));
    return 60 * span / (a - b);
}
TEST(reverb_size) {
    CHECK_NEAR(t60(0), 0.6, 0.2);
    CHECK_NEAR(t60(1), 3, 0.6);
}

TEST(reverb_loudness_is_sensible) {
    for (float size : {0.0f, 0.5f, 1.0f}) {
        With p{{P::reverb_on, 1}, {P::reverb_mix, 1}, {P::reverb_size, size}};
        const Vec wet = part(left(render(p, join({noise(3, -20), silence(1)})).main), 3.03f, 3.06f);
        CHECK_NEAR(level_db(wet), -24, 5);
    }
}

TEST(reverb_is_stereo_and_mono_safe) {
    With p{{P::reverb_on, 1}, {P::reverb_mix, 1}, {P::reverb_size, 0.7f}};
    const Vec out = render(p, join({noise(1, -20), silence(1)})).main;
    const Vec l = part(left(out), 1.05f, 1.5f), r = part(right(out), 1.05f, 1.5f), m = part(mono(out), 1.05f, 1.5f);
    float differ = 0;
    for (size_t i = 0; i < l.size(); ++i) differ = std::max(differ, std::abs(l[i] - r[i]));
    CHECK_OP(differ, >, 0.2 * peak(l));
    CHECK_OP(level_db(l) - level_db(m), <, 3);
    CHECK_NEAR(level_db(l), level_db(r), 2);
}

TEST(reverb_does_not_ring) {
    // the tail of a click should have no single note standing out
    With p{{P::reverb_on, 1}, {P::reverb_mix, 1}, {P::reverb_size, 0.6f}};
    Vec in = silence(3);
    in[4800] = 0.8f;
    const Vec tail = part(left(render(p, in).main), 0.4f, 2.5f);
    float top = -200, sum = 0;
    int n = 0;
    for (float f = 300; f < 4000; f *= 1.06f) { const float b = band_db(tail, f, f * 1.06f) - 10 * std::log10(f); top = std::max(top, b); sum += b; ++n; }
    CHECK_OP(top - sum / float(n), <, 9);
}

TEST(tail_fades_to_silence) {
    With p{{P::reverb_on, 1}, {P::reverb_mix, 1}, {P::reverb_size, 1}, {P::echo_on, 1}, {P::echo_mix, 1}, {P::echo_repeat, 0.8f}};
    Chain c(p);
    render(c, noise(1, -12));
    using Clock = std::chrono::steady_clock;
    auto cost = [&](float s) { const auto t = Clock::now(); const Out o = render(c, silence(s)); return std::pair(std::chrono::duration<double>(Clock::now() - t).count() / s, o); };
    const double busy = cost(2).first;
    render(c, silence(60));                                        // 0.8 repeats at 300 ms need a while
    const auto [idle, o] = cost(2);
    CHECK(peak(o.main) == 0);
    CHECK_OP(idle, <, busy * 1.5);
}
