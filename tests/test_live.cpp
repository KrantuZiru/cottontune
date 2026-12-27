#include "audio/drift.h"
#include "audio/fake.h"
#include "check.h"
#include "signals.h"
#include <chrono>
#include <numbers>
#include "audio/engine.h"
#include "app/sounds.h"

namespace {
struct Rig {
    FakeBackend* fake;
    Engine engine;
    Rig() : Rig(new FakeBackend) {}
    explicit Rig(FakeBackend* f) : fake(f), engine(std::unique_ptr<Backend>(f)) {}
    void standard(double mic_ppm = 0, double mon_ppm = 0) {
        fake->add({"mic", "Mic", 48000, 1}, false, mic_ppm);
        fake->add({"cable", "CABLE Input (VB-Audio Virtual Cable)", 48000, 2}, true);
        fake->add({"phones", "Headset", 48000, 2}, true, mon_ppm);
        fake->feed("mic", sine(440, 1, -12));
        engine.route("mic", "cable", "phones");
    }
    bool saw(Event::Kind k, Event::Role r) {
        bool yes = false;
        for (auto& e : engine.events()) yes |= e.kind == k && (k == Event::devices || e.role == r);
        return yes;
    }
    Vec tail(const char* id, float s) { const Vec v = left(fake->heard(id)); return Vec(v.end() - long(std::min<size_t>(v.size(), size_t(s * SR))), v.end()); }
};
}

TEST(drift_buffer_changes_rate_without_changing_pitch) {
    DriftBuffer b(44100, 48000, 900);
    Vec in(44100 * 3), out;
    for (size_t i = 0; i < in.size(); ++i) in[i] = 0.25f * float(std::sin(2 * std::numbers::pi * 440 * double(i) / 44100));
    size_t at = 0;
    for (int k = 0; k < 290; ++k) {
        b.push(&in[at], 441, k * 10.0); at += 441;
        float o[480];
        b.begin_pull(480, k * 10.0 + 1);
        b.pull(o, 480);
        out.insert(out.end(), o, o + 480);
    }
    CHECK_NEAR(pitch_hz(part(out, 1, 2.5f)), 440, 1);
    CHECK_NEAR(level_db(part(out, 1, 2.5f)), -12, 0.3);
    CHECK(b.underruns() == 0);
}

TEST(tone_reaches_cable_and_not_monitor) {
    Rig r; r.standard();
    r.engine.start();
    r.fake->run(2);
    const Vec v = r.tail("cable", 1);
    CHECK_NEAR(level_db(v), -12, 0.5);
    CHECK_NEAR(pitch_hz(v), 440, 0.5);
    CHECK(r.fake->times_opened("phones") == 0);    // the headset is not even touched
    CHECK(r.engine.status().state == Status::running);
}

TEST(monitor_joins_and_leaves_without_a_gap_on_the_cable) {
    Rig r; r.standard();
    r.engine.start();
    r.fake->run(1);
    r.fake->heard("cable");
    r.engine.params.set(P::monitor_on, 1);
    r.fake->run(1.5);
    CHECK_NEAR(level_db(r.tail("phones", 0.5f)), -18, 0.5);
    r.engine.params.set(P::monitor_on, 0);
    r.fake->run(1);
    const Vec v = left(r.fake->heard("cable"));
    CHECK_OP(max_step(v), <=, 1.1f * max_step(sine(440, 0.1f, -12)));
    CHECK_NEAR(level_db(v), -12, 0.2);
}

TEST(mic_44100_stereo_keeps_pitch) {
    Rig r; r.standard();
    r.fake->add({"cam", "Webcam", 44100, 2}, false);
    Vec t(44100);
    for (size_t i = 0; i < t.size(); ++i) t[i] = 0.25f * float(std::sin(2 * std::numbers::pi * 440 * double(i) / 44100));
    r.fake->feed("cam", t);
    r.engine.route("cam", "cable", "");
    r.engine.start();
    r.fake->run(4);
    const Vec v = r.tail("cable", 1);
    CHECK_NEAR(pitch_hz(v), 440, 1);
    CHECK_NEAR(level_db(v), -12, 0.5);
}

TEST(cable_at_44100_keeps_pitch) {
    Rig r; r.standard();
    r.fake->add({"cable441", "CABLE", 44100, 2}, true);
    r.engine.route("mic", "cable441", "");
    r.engine.start();
    r.fake->run(4);
    CHECK_NEAR(pitch_hz(r.tail("cable441", 1)) * 44100 / 48000, 440, 1);
    CHECK(r.engine.status().dropouts == 0);
}

TEST(ten_minutes_with_clock_drift) {
    Rig r; r.standard(200, -200);
    r.engine.params.set(P::monitor_on, 1);
    r.engine.start();
    r.fake->run(5);
    r.engine.status();
    float lo = 1e9f, hi = 0, mlo = 1e9f, mhi = 0;
    for (int k = 0; k < 600; ++k) {
        r.fake->run(1);
        const Status s = r.engine.status();
        lo = std::min(lo, s.delay_ms); hi = std::max(hi, s.delay_ms);
        mlo = std::min(mlo, s.monitor_delay_ms); mhi = std::max(mhi, s.monitor_delay_ms);
    }
    CHECK(r.engine.status().dropouts == 0);
    CHECK_OP(hi - lo, <, 10);
    CHECK_OP(mhi - mlo, <, 10);
    CHECK_NEAR(pitch_hz(r.tail("phones", 1)), 440, 0.5);
}

TEST(small_periods_give_low_delay) {
    Rig r;
    r.fake->add({"mic", "Mic", 48000, 1}, false, 0, 144);
    r.fake->add({"cable", "CABLE", 48000, 2}, true, 0, 144);
    r.fake->feed("mic", sine(440, 1, -12));
    r.engine.route("mic", "cable", "");
    r.engine.start();
    r.fake->run(10);
    const Status s = r.engine.status();
    CHECK(s.dropouts == 0);
    CHECK_OP(s.delay_ms, <=, 25);
    CHECK_OP(s.delay_ms, >, 5);
}

TEST(removed_mic_reports_lost_and_stays_up) {
    Rig r; r.standard();
    r.engine.start();
    r.fake->run(1);
    r.engine.events();
    r.fake->remove("mic");
    r.fake->run(1);
    bool lost = false, devices = false;
    for (auto& e : r.engine.events()) {
        lost |= e.kind == Event::lost && e.role == Event::mic && e.text == "mic";
        devices |= e.kind == Event::devices;
    }
    CHECK(lost);
    CHECK(devices);
    CHECK(peak(r.tail("cable", 0.5f)) < 1e-4f);
    CHECK(r.engine.status().state == Status::recovering);
    r.fake->add({"mic", "Mic", 48000, 1}, false);     // same mic comes back
    r.fake->run(2);
    CHECK_NEAR(level_db(r.tail("cable", 0.5f)), -12, 0.5);
}

TEST(device_reset_recovers) {
    for (const char* id : {"mic", "cable", "phones"}) {
        Rig r; r.standard();
        r.engine.params.set(P::monitor_on, 1);
        r.engine.start();
        r.fake->run(1);
        r.engine.events();
        r.fake->reset(id);
        r.fake->run(2);
        CHECK(r.engine.status().state == Status::running);
        CHECK(!r.saw(Event::lost, Event::mic));
        CHECK_NEAR(level_db(r.tail("cable", 0.3f)), -12, 0.5);
        CHECK_NEAR(level_db(r.tail("phones", 0.3f)), -18, 0.5);
    }
}

TEST(monitor_lost_does_not_disturb_cable) {
    Rig r; r.standard();
    r.engine.params.set(P::monitor_on, 1);
    r.engine.start();
    r.fake->run(2);
    r.fake->heard("cable");
    const int before = r.engine.status().dropouts;
    r.fake->remove("phones");
    r.fake->run(1);
    CHECK(r.saw(Event::lost, Event::monitor));
    CHECK(!r.engine.params.on(P::monitor_on));
    CHECK(r.engine.status().dropouts == before);
    CHECK_OP(max_step(left(r.fake->heard("cable"))), <=, 1.1f * max_step(sine(440, 0.1f, -12)));
}

TEST(no_cable_still_feeds_monitor) {
    Rig r; r.standard();
    r.engine.route("mic", "", "phones");
    r.engine.params.set(P::monitor_on, 1);
    r.engine.start();
    r.fake->run(2);
    CHECK_NEAR(level_db(r.tail("phones", 0.5f)), -18, 0.5);
    r.engine.route("mic", "cable", "phones");         // the cable appears later
    r.fake->run(2);
    CHECK_NEAR(level_db(r.tail("phones", 0.5f)), -18, 0.5);
    CHECK_NEAR(level_db(r.tail("cable", 0.5f)), -12, 0.5);
}

TEST(changing_mic_keeps_cable_open) {
    Rig r; r.standard();
    r.fake->add({"mic2", "Other", 48000, 1}, false);
    r.fake->feed("mic2", sine(330, 1, -12));
    r.engine.start();
    r.fake->run(1);
    r.engine.route("mic2", "cable", "phones");
    r.fake->run(1);
    CHECK_NEAR(pitch_hz(r.tail("cable", 0.5f)), 330, 0.5);
    CHECK(r.fake->times_opened("cable") == 1);
}

TEST(refused_device_reports_one_error) {
    Rig r; r.standard();
    r.fake->refuse("mic", true);
    r.engine.start();
    r.fake->run(3);
    int errors = 0;
    for (auto& e : r.engine.events()) errors += e.kind == Event::error;
    CHECK(errors == 1);
    CHECK(r.engine.status().state == Status::recovering);
    r.fake->refuse("mic", false);
    r.fake->run(1);
    CHECK(r.engine.status().state == Status::running);
}

TEST(start_stop_50_times) {
    const auto t0 = std::chrono::steady_clock::now();
    Rig r; r.standard();
    for (int i = 0; i < 50; ++i) {
        r.engine.params.set(P::monitor_on, float(i & 1));
        r.engine.start();
        r.fake->run(0.03 * (i % 7));
        r.engine.stop();
        CHECK(r.engine.status().state == Status::off);
        r.fake->run(0.05);
    }
    CHECK_OP(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), <, 10);
}

static int dropouts_with(double mic_ppm, double phones_ppm, int rate, int period) {
    Rig r;
    r.fake->add({"mic", "Mic", rate, 1}, false, mic_ppm, period);
    r.fake->add({"cable", "CABLE Input (VB-Audio Virtual Cable)", 48000, 2}, true, 0, period);
    r.fake->add({"phones", "Headset", 48000, 2}, true, phones_ppm, period);
    r.fake->feed("mic", sine(440, 1, -12));
    r.engine.route("mic", "cable", "phones");
    r.engine.params.set(P::monitor_on, 1);
    r.engine.start();
    r.fake->run(100);
    return r.engine.status().dropouts;
}
// Separate tests, so they run at the same time.
TEST(clocks_apart_never_run_dry_44k) { CHECK(dropouts_with(-150, 120, 44100, 480) == 0); }
TEST(clocks_apart_never_run_dry_headset) { CHECK(dropouts_with(0, 120, 48000, 480) == 0); }
TEST(clocks_apart_never_run_dry_short_periods) { CHECK(dropouts_with(100, 100, 48000, 144) == 0); }
TEST(clocks_far_apart_never_run_dry) { CHECK(dropouts_with(250, -250, 48000, 480) == 0); }
TEST(clocks_far_apart_never_run_dry_short_periods) { CHECK(dropouts_with(-250, 250, 48000, 144) == 0); }

// ---- found in review ----

static void sound(Rig& r, const char* name, int root = 0) {
    Settings s;
    choose_sound(s, name);
    for (auto& [p, v] : resolve(chosen(s), {}, root, 0).values) r.engine.params.set(p, v);
}
static float clicks(const Vec& v, float normal) { return max_step(v) / normal; }

TEST(restart_plays_nothing_old_and_does_not_click) {
    for (const char* name : {"Polished", "Dreamy", "Big chorus"}) {
        Rig r; r.standard();
        sound(r, name);
        r.fake->feed("mic", sine(220, 1, -12));
        r.engine.start();
        r.fake->run(2);
        const float normal = max_step(r.tail("cable", 1));
        for (int k = 0; k < 12; ++k) {
            r.engine.stop();
            r.fake->run(0.2 + 0.003 * k);
            r.fake->heard("cable");
            r.engine.start();
            r.fake->run(0.4);
            CHECK_OP(clicks(left(r.fake->heard("cable")), normal), <=, 1.6);
        }
        r.engine.stop();
        r.fake->run(0.5);
        r.fake->feed("mic", silence(1));
        r.fake->heard("cable");
        r.engine.start();
        r.fake->run(1);
        CHECK_OP(peak(r.fake->heard("cable")), <, 1e-3);
    }
}
TEST(hear_myself_on_low_delay_plays_nothing_old) {
    Rig r; r.standard();
    sound(r, "Dreamy");
    r.engine.params.set(P::monitor_low_delay, 1);
    r.engine.params.set(P::monitor_on, 1);
    r.engine.start();
    r.fake->run(2);
    r.engine.params.set(P::monitor_on, 0);
    r.fake->run(0.5);
    r.fake->feed("mic", silence(1));
    r.fake->run(20);
    r.fake->heard("phones");
    r.engine.params.set(P::monitor_on, 1);
    r.fake->run(1);
    CHECK_OP(peak(r.fake->heard("phones")), <, 1e-3);
}
TEST(changing_or_resetting_the_mic_does_not_click) {
    Rig r; r.standard();
    r.fake->add({"mic2", "Other", 48000, 1}, false);
    r.fake->feed("mic2", sine(330, 1, -12));
    r.engine.start();
    r.fake->run(1);
    const float normal = max_step(sine(440, 0.1f, -12));
    for (int k = 0; k < 20; ++k) {
        r.fake->heard("cable");
        if (k & 1) r.fake->reset(k & 2 ? "mic" : "mic2");
        else r.engine.route(k & 2 ? "mic" : "mic2", "cable", "phones");
        r.fake->run(0.3 + 0.0013 * k);
        CHECK_OP(clicks(left(r.fake->heard("cable")), normal), <=, 1.6);
    }
}
TEST(mic_gain_waits_for_its_mic) {
    Rig r; r.standard();
    r.fake->add({"quiet", "Quiet", 48000, 1}, false);
    r.fake->feed("quiet", sine(330, 1, -36));
    r.engine.start();
    r.fake->run(1);
    r.fake->heard("cable");
    r.engine.route("quiet", "cable", "phones", 24);
    r.fake->run(1);
    const Vec v = left(r.fake->heard("cable"));
    CHECK_OP(peak(v), <=, 0.27);                            // the old mic never gets the new mic's 24 dB
    CHECK_NEAR(level_db(part(v, 0.6f, 0.9f)), -12, 0.5);
}
TEST(a_stall_is_one_dropout_and_the_delay_comes_back_down) {
    for (int period : {144, 480}) {
        Rig r;
        r.fake->add({"mic", "Mic", 48000, 1}, false, 0, period);
        r.fake->add({"cable", "CABLE", 48000, 2}, true, 0, period);
        r.fake->feed("mic", sine(440, 1, -12));
        r.engine.route("mic", "cable", "");
        r.engine.start();
        r.fake->run(10);
        const float before = r.engine.status().delay_ms;
        for (int k = 0; k < 3; ++k) {
            const int had = r.engine.status().dropouts;
            r.fake->stall("mic", 60);
            r.fake->run(2);
            CHECK_OP(r.engine.status().dropouts - had, <=, 1);
        }
        CHECK_NEAR(level_db(r.tail("cable", 0.5f)), -12, 0.5);
        r.fake->run(90);
        CHECK_OP(r.engine.status().delay_ms - before, <=, 2.5);
    }
}
// A busy PC is late now and then. Spare sound that keeps being needed must not be given back every time.
TEST(spare_sound_that_is_often_needed_is_kept) {
    DriftBuffer b(48000, 48000, 48 * 23);          // 10 ms in, 10 ms out, 3 ms spare
    const Vec in(480, 0.1f);
    Vec out(480);
    double b_time = 0;
    const auto run = [&](int minutes) {            // the giver is late once every 40 s
        const int had = b.underruns();
        for (int k = 1; k <= minutes * 6000; ++k) {
            const double t = b_time += 10;
            const bool late = k % 4000 == 0;
            if (!late) b.push(in.data(), 480, t);
            b.begin_pull(480, t + 4.5);
            b.pull(out.data(), 480);
            if (late) b.push(in.data(), 480, t + 6);
        }
        return b.underruns() - had;
    };
    const int first = run(15), then = run(15);
    CHECK_OP(first, >=, 1);                        // or the test proves nothing
    CHECK_OP(first, <=, 8);
    CHECK_OP(then, <=, 2);
}
TEST(hear_myself_remembers_how_much_spare_sound_it_needs) {
    Rig r; r.standard();
    r.engine.start();
    r.fake->run(2);
    const auto late = [&] {
        const int had = r.engine.status().dropouts;
        r.fake->stall("cable", 12);
        r.fake->run(1);
        return r.engine.status().dropouts - had;
    };
    const auto hear = [&](bool on) { r.engine.params.set(P::monitor_on, on); r.fake->run(2); };
    hear(true);
    int needed = 0;
    for (int calm = 0; calm < 6 && needed < 30; ++needed) calm = late() ? 0 : calm + 1;
    CHECK_OP(needed, >, 6);                        // or the test proves nothing
    hear(false);
    hear(true);
    int again = 0;
    for (int k = 0; k < 6; ++k) again += late();
    CHECK_OP(again, ==, 0);
}
TEST(gaps_inside_the_devices_are_counted) {
    Rig r; r.standard();
    r.engine.start();
    r.fake->run(1);
    const int had = r.engine.status().dropouts;
    r.fake->gap("mic", 2); r.fake->gap("cable", 3);
    r.fake->run(0.1);
    const Status s = r.engine.status();
    CHECK(s.mic_gaps == 2 && s.cable_gaps == 3 && s.headset_gaps == 0);
    CHECK_OP(s.dropouts - had, ==, 5);
    r.fake->reset("cable");                                    // and not forgotten when a device is reopened
    r.fake->run(2);
    CHECK_OP(r.engine.status().cable_gaps, ==, 3);
}
TEST(empty_device_lists_during_a_reset_do_not_stick) {
    Rig r; r.standard();
    r.engine.start();
    r.fake->run(1);
    r.fake->blank_lists(6);
    r.fake->reset("cable");
    r.fake->run(15);
    CHECK(r.engine.status().state == Status::running);
    CHECK_NEAR(level_db(r.tail("cable", 0.5f)), -12, 0.5);
}
TEST(headset_works_while_the_cable_refuses) {
    Rig r; r.standard();
    r.fake->refuse("cable", true);
    r.engine.params.set(P::monitor_on, 1);
    r.engine.start();
    r.fake->run(3);
    r.fake->heard("phones");
    r.fake->run(3);
    const Vec v = left(r.fake->heard("phones"));
    CHECK_NEAR(level_db(v), -18, 0.5);
    CHECK_OP(max_step(v), <=, 0.6f * max_step(sine(440, 0.1f, -12)));   // trying the cable again is not heard
    CHECK(r.engine.status().state == Status::recovering);
    r.fake->refuse("cable", false);
    r.fake->run(3);
    CHECK(r.engine.status().state == Status::running);
    CHECK_NEAR(level_db(r.tail("cable", 0.5f)), -12, 0.5);
    CHECK_NEAR(level_db(r.tail("phones", 0.5f)), -18, 0.5);
}
