#include "voice/hsvc_hear.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include "dsp/fourier.h"

namespace {
using Floats = std::vector<float>;
float highest(Floats v, float share) {                     // the value that this share of them is below
    std::sort(v.begin(), v.end());
    const float at = share * float(v.size() - 1);
    const size_t i = size_t(at), j = std::min(i + 1, v.size() - 1);
    return v[i] + (at - float(i)) * (v[j] - v[i]);
}
}

Loud loudness(const Floats& x, int step) {
    static const Fourier fourier(1024);
    static const Floats window = [] { Floats w(960); for (size_t i = 0; i < 960; ++i) w[i] = float(0.5 - 0.5 * std::cos(2 * std::numbers::pi * double(i) / 960)); return w; }();
    const auto at = [&](long i) { return i >= 0 && i < long(x.size()) ? x[size_t(i)] : 0.0f; };
    const long start = long(step) * 480;
    double sum = 0;
    for (long i = start - 240; i < start + 720; ++i) sum += double(at(i)) * at(i);
    Floats re(1024), im(1024);
    for (long i = 0; i < 960; ++i) re[size_t(i + 32)] = at(start - 480 + i) * window[size_t(i)];
    fourier.run(re.data(), im.data());
    double high = 0;
    for (size_t k = 64; k <= 512; ++k) high += double(re[k]) * re[k] + double(im[k]) * im[k];
    const auto db = [](double power) { return float(20 * std::log10(std::max(std::sqrt(power + 1e-12), 1e-6))); };
    return {db(sum / 960), db(high / (512.0 * 512 * 449))};
}

Heard pitch_from(const float* salience, int steps) {
    Heard h{Floats(size_t(steps)), Floats(size_t(steps))};
    for (int t = 0; t < steps; ++t) {
        const float* s = salience + t * 360;
        const int best = int(std::max_element(s, s + 360) - s);
        h.sure[size_t(t)] = s[best];
        if (s[best] <= 0.03f) continue;
        double sum = 0, weight = 0;                        // the average around the likeliest, in cents above 10 Hz
        for (int i = std::max(best - 4, 0); i <= std::min(best + 4, 359); ++i) { sum += s[i] * (20 * i + 1997.3794084376191); weight += s[i]; }
        h.hz[size_t(t)] = float(10 * std::exp2(sum / weight / 1200));
    }
    return h;
}

void clean(Heard& h, const std::vector<Loud>& loud) {
    Floats &hz = h.hz, &sure = h.sure, e;
    const size_t n = hz.size();
    if (n == 0) return;
    for (const Loud& l : loud) e.push_back(l.all);
    const float floor = std::clamp(highest(e, n >= 8 ? 0.98f : 1.0f) - 34, -58.0f, -42.0f), tail = std::max(floor - 8, -58.0f);
    const auto close = [&](size_t i) { return std::abs(std::log2(std::max(hz[i], 1.0f) / std::max(hz[i - 1], 1.0f))) <= 2.5f / 12; };
    std::vector<char> keep(n), quiet(n);                   // quiet: may only stay as the end or start of a note
    for (size_t i = 0; i < n; ++i) {
        sure[i] = std::clamp(sure[i], 0.0f, 1.0f);
        const bool sung = hz[i] > 1;
        keep[i] = sung && e[i] >= floor && !(e[i] < floor + 8 && sure[i] < 0.2f);
        quiet[i] = sung && e[i] >= tail && sure[i] >= 0.08f;
    }
    for (int round = 0; round < 4; ++round) {
        const std::vector<char> was = keep;
        for (size_t i = 0; i < n; ++i) if (quiet[i] && ((i > 0 && was[i - 1] && close(i)) || (i + 1 < n && was[i + 1] && close(i + 1)))) keep[i] = 1;
    }
    for (size_t a = 0, b; a < n; a = b) {                  // shorter than 30 ms: not singing
        for (b = a + 1; b < n && keep[b] == keep[a];) ++b;
        if (!keep[a] || (b - a < 3 && n >= 3)) for (size_t i = a; i < b; ++i) hz[i] = sure[i] = 0;
    }
    for (size_t a = 1, b; a < n; a = b) {
        for (b = a; b < n && hz[b] <= 1;) ++b;
        if (b == a) { ++b; continue; }
        if (b - a > 2 || b == n || n < 4 || hz[a - 1] <= 1) continue;
        const float before = hz[a - 1], after = hz[b], lowest = *std::min_element(&e[a], &e[a] + (b - a));
        if (std::min(sure[a - 1], sure[b]) < 0.2f || std::abs(12 * std::log2(after / before)) > 3 || std::min(e[a - 1], e[b]) - lowest > 8 || lowest < tail) continue;
        const float left = sure[a - 1], right = sure[b];
        for (size_t i = a; i < b; ++i) {
            const float r = float(i - a + 1) / float(b - a + 1);
            hz[i] = std::exp2(std::log2(before) * (1 - r) + std::log2(after) * r);
            sure[i] = std::max(sure[i], 0.65f * (left * (1 - r) + right * r));
        }
    }
}

float LoudnessFollower::next(const std::vector<Loud>& loud, const Floats& hz) {
    constexpr size_t MOST = 1000;
    constexpr float PER_STEP = 0.03f;                      // 3 dB a second
    for (size_t i = 0; i < loud.size(); ++i) {
        if (hz[i] <= 1 || loud[i].all <= -68) continue;
        if (sung_.size() < MOST) sung_.push_back(loud[i].all);
        else { sung_[at_] = loud[i].all; at_ = (at_ + 1) % MOST; }
    }
    if (sung_.empty()) return 0;
    const float top = highest(sung_, 0.98f);
    double power = 0, count = 0;
    for (const float e : sung_) if (e >= top - 22) { power += std::pow(10.0, e / 10); ++count; }
    const float want = std::clamp(std::min(-17.5f - float(10 * std::log10(power / count)), -10.5f - top), -10.0f, 30.0f);
    const float most = PER_STEP * float(loud.size());
    gain_ = known_ ? gain_ + std::clamp(want - gain_, -most, most) : want;
    known_ = true;
    return gain_;
}
