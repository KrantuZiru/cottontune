// A stand-in for the voice model: whatever is sung, the new voice is a steady 500 Hz.
#pragma once
#include "check.h"
#include "signals.h"
#include "voice/stage.h"
#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <thread>

using namespace std::chrono_literals;

struct VoiceKnobs {
    std::atomic<bool> hold{false}, stuck{false}, breaks{false}, echoes{false};      // stuck: never finishes loading; echoes: gives the real voice back, to measure delay
    std::atomic<int> calls{0}, sleep_ms{0}, chunk_ms{0}, step_ms{0}, loads{0};
    std::string refuse;                                                // why it can't be loaded; set before choosing it
    std::atomic<float> last_hz{0}, middle_hz{0}, first_hz{0}, tone{500};
    std::mutex lock;
    Vec pitches;                                                       // the newest for each 10 ms, if nothing was skipped
};
struct FakeConverter : Converter {
    std::shared_ptr<VoiceKnobs> c;
    double phase = 0;
    explicit FakeConverter(std::shared_ptr<VoiceKnobs> k) : c(std::move(k)) {}
    int rate() const override { return c->echoes ? 16000 : 40000; }
    Vec convert(const Vec& audio, const Vec& hz) override {
        ++c->calls;
        if (c->sleep_ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(c->sleep_ms));
        while (c->hold) std::this_thread::sleep_for(1ms);
        if (c->breaks) throw std::runtime_error("the card went away");
        if (audio.size() != hz.size() * 160 || int(hz.size()) != 100 + c->chunk_ms / 10) throw std::runtime_error("wrong sizes");
        c->first_hz = hz.front();
        c->last_hz = hz.back();
        c->middle_hz = hz[hz.size() / 2];
        {
            std::lock_guard g(c->lock);
            const size_t step = size_t(c->step_ms > 0 ? c->step_ms : c->chunk_ms) / 10, seen = std::min(c->pitches.size(), hz.size() - step);
            c->pitches.resize(c->pitches.size() - seen);
            c->pitches.insert(c->pitches.end(), hz.end() - long(seen + step), hz.end());
        }
        const size_t n = size_t(c->chunk_ms + 40) * size_t(rate()) / 1000;
        if (c->echoes) return Vec(audio.end() - long(n), audio.end());
        Vec v(n);
        phase += 1.7;                                                  // no chunk starts where the last one stopped
        for (size_t i = 0; i < n; ++i) v[i] = 0.25f * float(std::sin(phase + 2 * std::numbers::pi * double(c->tone) * double(i) / 40000));
        return v;
    }
};
inline VoiceStage::Loader loads(std::shared_ptr<VoiceKnobs> c) {
    return [c](int ms) {
        while (c->stuck) std::this_thread::sleep_for(1ms);
        if (!c->refuse.empty()) throw std::runtime_error(c->refuse);
        c->chunk_ms = ms;
        ++c->loads;
        return std::make_unique<FakeConverter>(c);
    };
}
inline bool soon(const std::function<bool()>& yes) {
    const auto stop = std::chrono::steady_clock::now() + 3s;
    while (!yes() && std::chrono::steady_clock::now() < stop) std::this_thread::sleep_for(1ms);
    return yes();
}
inline bool wait_for(const VoiceStage& s, VoiceStage::State want) { return soon([&] { return s.state() == want; }); }

// A stand-in for a voice that remembers: gives back what it heard, 50 ms late, as a real one would
struct FakeFlow : Converter {
    struct Knobs {
        std::atomic<bool> hold{false}, right_sizes{true};
        std::atomic<int> calls{0}, afresh{0};
        std::mutex lock;
        std::vector<Step> steps;
    };
    std::shared_ptr<Knobs> c;
    struct { int chunk_ms, ahead_ms; } cut;
    Vec late = Vec(2400, 0.0f);
    FakeFlow(std::shared_ptr<Knobs> k, int chunk_ms, int ahead_ms) : c(std::move(k)), cut{chunk_ms, ahead_ms} {}
    int rate() const override { return 48000; }
    Vec convert(const Vec&, const Vec&) override { throw std::runtime_error("wrong way"); }
    std::optional<Flow> flow() const override { return Flow{cut.chunk_ms, cut.ahead_ms, 2010, 50}; }
    Vec sing(const Vec& audio, const std::vector<Step>& steps, bool afresh) override {
        const size_t chunk = size_t(cut.chunk_ms * 48), ahead = size_t(cut.ahead_ms * 48);
        if (audio.size() != 2010 * 48 + chunk + ahead || steps.size() != size_t(cut.chunk_ms / 10)) c->right_sizes = false;
        ++c->calls;
        c->afresh += afresh;
        while (c->hold) std::this_thread::sleep_for(1ms);
        if (afresh) late.assign(2400, 0.0f);
        { std::lock_guard g(c->lock); c->steps.insert(c->steps.end(), steps.begin(), steps.end()); }
        late.insert(late.end(), audio.end() - long(ahead + chunk), audio.end() - long(ahead));
        Vec y(late.begin(), late.begin() + long(chunk));
        late.erase(late.begin(), late.begin() + long(chunk));
        return y;
    }
};
