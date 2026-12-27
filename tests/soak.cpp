// A long run with every effect on, on simulated devices whose clocks disagree. Simulated time runs as fast as the PC allows.
// tests.exe --soak <minutes> [mic clock error] [headset clock error] [mic rate] [device period]
#include <windows.h>
#include <psapi.h>
#include <chrono>
#include <cstdio>
#include "audio/engine.h"
#include "audio/fake.h"
#include "signals.h"

int soak(int minutes, double mic_ppm, double phones_ppm, int rate, int period) {
    auto* fake = new FakeBackend;
    Engine engine{std::unique_ptr<Backend>(fake)};
    fake->add({"mic", "Mic", rate, 1}, false, mic_ppm, period);
    fake->add({"cable", "CABLE Input", 48000, 2}, true, 0, period);
    fake->add({"phones", "Headset", 48000, 2}, true, phones_ppm, period);
    fake->feed("mic", join({voice([](float t) { return 200 + 60 * std::sin(1.3f * t) + 3 * std::sin(35 * t); }, 9), silence(1)}));
    auto& p = engine.params;
    for (int i = int(P::lowcut_on); i <= int(P::reverb_on); ++i) p.set(P(i), 1);
    for (P x : {P::comp_amount, P::deess_amount, P::warmth_amount, P::doubles, P::harm_up, P::harm_down, P::octave, P::echo_mix, P::reverb_mix, P::tune_amount}) p.set(x, 0.5f);
    p.set(P::key_root, 0);
    p.set(P::monitor_on, 1);
    p.set(P::monitor_low_delay, 1);
    engine.route("mic", "cable", "phones");
    engine.start();
    const auto memory = [] {
        PROCESS_MEMORY_COUNTERS_EX m{};
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
        return double(m.PrivateUsage) / 1048576;
    };
    const auto t0 = std::chrono::steady_clock::now();
    float low[2] = {1e9f, 1e9f}, high[2] = {0, 0}, top = 0;
    double start = 0, most = 0;
    bool fine = true;
    for (int s = 0; s < minutes * 60; s += 5) {
        fake->run(5);
        const Status st = engine.status();
        if (s < 60) { start = most = memory(); fake->heard("phones"); continue; }
        const float d[2] = {st.delay_ms, st.monitor_delay_ms};
        for (int i = 0; i < 2; ++i) { low[i] = std::min(low[i], d[i]); high[i] = std::max(high[i], d[i]); }
        most = std::max(most, memory());
        const Vec v = fake->heard("cable");
        fine = fine && all_finite(v) && st.state == Status::running;
        top = std::max(top, peak(v));
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const int dropouts = engine.status().dropouts;
    std::printf("%d min, clocks %+.0f/%+.0f ppm, %d Hz, period %d: %d dropouts, cable delay %.1f-%.1f ms, headset %.1f-%.1f ms, peak %.3f, memory +%.2f MB, %.1f%% of one core\n",
                minutes, mic_ppm, phones_ppm, rate, period, dropouts, low[0], high[0], low[1], high[1], top, most - start, took / (minutes * 60) * 100);
    const bool ok = fine && dropouts == 0 && most - start < 5 && top <= 1 && high[0] - low[0] < 3;
    std::printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
