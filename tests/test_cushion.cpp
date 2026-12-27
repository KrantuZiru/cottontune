#include "audio/cushion.h"
#include "check.h"
#include <vector>

// A device that plays `period` frames at a time. The app wakes `late_ms` after each step. Returns steps with nothing to play.
static int silent_steps(Cushion& c, int period, int steps, const std::vector<double>& late_ms) {
    const double step = period / 48.0;
    int left = c.hold(), silent = 0;
    double awake = step;                               // when the app gets to refill
    for (int k = 1; k <= steps; ++k) {
        const double now = k * step;
        while (awake < now - 1e-9) { left += c.refill(left); awake = std::max(now, awake + step); }
        if (left < period) { ++silent; left = 0; } else left -= period;
        awake = std::max(awake, now + late_ms[size_t(k) % late_ms.size()]);
    }
    return silent;
}

TEST(busy_pc_leaves_no_gap_at_the_cable) {
    for (int period : {128, 160, 480}) {
        Cushion c(period, 48000, 48000);
        std::vector<double> late(2000, 0.3);
        for (size_t i = 100; i < late.size(); i += 200) late[i] = 9;     // up to 9 ms late now and then
        CHECK_OP(silent_steps(c, period, 20000, late), ==, 0);
        CHECK_OP(c.ran_out(), ==, 0);
    }
}
// Windows gives a stream room for about two steps, so small steps leave no room for a cushion. VB-CABLE offers 128-480.
TEST(real_devices_get_a_real_cushion) {
    const struct { int least, unit, most, rate; } offers[] = {{128, 1, 480, 48000}, {128, 32, 480, 48000}, {480, 480, 480, 48000}, {118, 1, 441, 44100}};
    for (auto& o : offers) {
        const int period = pick_period(o.least, o.unit, o.most, o.rate);
        CHECK(period >= o.least && period <= o.most && period % o.unit == 0);
        Cushion c(period, o.rate, period * 2 + 24);
        CHECK_OP(c.hold() * 1000.0 / o.rate, >=, 14.9);
        CHECK_OP(c.hold() * 1000.0 / o.rate, <=, 20.1);
        std::vector<double> late(2000, 0.3);
        for (size_t i = 100; i < late.size(); i += 200) late[i] = 7;
        CHECK_OP(silent_steps(c, period, 20000, late), ==, 0);
    }
}
TEST(cushion_is_no_bigger_than_needed) {
    CHECK_OP(Cushion(128, 48000, 48000).hold(), <=, 48 * 18);
    CHECK_OP(Cushion(480, 48000, 48000).hold(), ==, 960);                // 10 ms devices stay as they were
    CHECK_OP(Cushion(441, 44100, 44100).hold(), ==, 882);
    CHECK_OP(Cushion(128, 48000, 512).hold(), <=, 512);                  // never more than the device can take
}
TEST(cushion_grows_when_it_runs_out) {
    Cushion c(128, 48000, 48000);
    const int before = c.hold();
    CHECK_OP(c.refill(0), >, before);
    CHECK_OP(c.ran_out(), ==, 1);
    for (int i = 0; i < 100; ++i) c.refill(0);
    CHECK_OP(c.hold(), <=, 48 * 40);                                     // but not without end
    Cushion small(128, 48000, 900);
    for (int i = 0; i < 100; ++i) small.refill(0);
    CHECK_OP(small.hold(), <=, 900);
}
