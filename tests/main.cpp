#include "check.h"
#include "audio/backend.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

std::vector<TestCase>& all_tests() { static std::vector<TestCase> t; return t; }

static thread_local std::vector<std::string>* current = nullptr;

void fail_check(const char* file, int line, const std::string& what) {
    if (current && current->size() < 8)
        current->push_back(std::string(file) + ":" + std::to_string(line) + "  " + what);
}

int soak(int minutes, double mic_ppm, double phones_ppm, int rate, int period);

int main(int argc, char** argv) {
    const std::string filter = argc > 1 ? argv[1] : "";
    if (filter == "--list-devices") {           // reads names only; opens nothing
        auto b = wasapi_backend();
        for (bool out : {false, true})
            for (auto& d : b->devices(out)) std::printf("%s  %s  %d Hz  %d ch\n", out ? "out" : "in ", d.name.c_str(), d.rate, d.channels);
        return 0;
    }
    if (filter == "--soak") {
        const auto arg = [&](int i, double other) { return argc > i ? std::atof(argv[i]) : other; };
        return soak(int(arg(2, 60)), arg(3, 80), arg(4, -60), int(arg(5, 48000)), int(arg(6, 480)));
    }
    std::vector<TestCase> todo;
    for (auto& t : all_tests()) if (t.name.find(filter) != std::string::npos) todo.push_back(t);
    std::sort(todo.begin(), todo.end(), [](auto& a, auto& b) { return a.name < b.name; });

    std::atomic<size_t> next{0};
    std::atomic<int> failed{0}, skipped{0};
    std::mutex out;
    auto work = [&] {
        for (size_t i; (i = next++) < todo.size();) {
            std::vector<std::string> problems;
            current = &problems;
            std::string skip;
            const auto t0 = std::chrono::steady_clock::now();
            try { todo[i].run(); }
            catch (const SkipTest& s) { skip = s.why; }
            catch (const std::exception& e) { problems.push_back(std::string("exception: ") + e.what()); }
            catch (...) { problems.push_back("something else was thrown"); }
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::lock_guard lock(out);
            if (!problems.empty()) ++failed;
            if (!skip.empty()) ++skipped;
            std::printf("%s %s (%.2f s)%s%s\n", !problems.empty() ? "FAIL" : skip.empty() ? "ok  " : "skip",
                        todo[i].name.c_str(), secs, skip.empty() ? "" : "  ", skip.c_str());
            for (auto& p : problems) std::printf("       %s\n", p.c_str());
            std::fflush(stdout);
        }
    };
    std::stable_partition(todo.begin(), todo.end(), [](auto& t) { return t.name.find("minutes") != std::string::npos; });   // long ones first
    std::vector<std::thread> pool;
    const unsigned n = std::max(1u, std::min(12u, std::thread::hardware_concurrency() / 2));
    for (unsigned i = 0; i < n; ++i) pool.emplace_back(work);
    for (auto& t : pool) t.join();

    std::printf("%d of %d passed, %d skipped, %d failed\n", int(todo.size()) - failed.load() - skipped.load(),
                int(todo.size()), skipped.load(), failed.load());
    return failed || todo.empty() ? 1 : 0;
}
