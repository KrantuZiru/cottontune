// Changes the sample rate by an exact ratio, such as 48000 to 16000 or 40000 to 48000. Not for audio threads.
#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <vector>

class Resampler {
public:
    Resampler(int from, int to) : up_(to / std::gcd(from, to)), down_(from / std::gcd(from, to)) {
        constexpr double BETA = 8;                         // Kaiser window, about 80 dB
        const int reach = ZEROS * std::max(up_, down_);
        taps_ = (2 * reach) / up_ + 1;
        h_.assign(size_t(taps_ * up_), 0);
        const double cut = 0.92 / std::max(up_, down_);
        for (int i = 0; i <= 2 * reach && i < taps_ * up_; ++i) {
            const double x = i - reach, r = x / reach;
            const double s = x == 0 ? cut : std::sin(std::numbers::pi * cut * x) / (std::numbers::pi * x);
            h_[size_t(i)] = float(s * bessel(BETA * std::sqrt(std::max(0.0, 1 - r * r))) / bessel(BETA) * up_);
        }
        past_.assign(size_t(2 * taps_), 0);
    }
    void clear() { std::fill(past_.begin(), past_.end(), 0.0f); at_ = 0; next_ = 0; }
    void push(const float* x, size_t n, std::vector<float>& out) {
        for (size_t i = 0; i < n; ++i) {
            past_[size_t(at_)] = past_[size_t(at_ + taps_)] = x[i];        // twice, so that any stretch is in one piece
            at_ = (at_ + 1) % taps_;
            for (; next_ < up_; next_ += down_) {
                const float* newest = &past_[size_t(at_ + taps_ - 1)];
                const float* h = &h_[size_t(next_)];
                float s[4] = {};                               // four sums side by side: much quicker
                int k = 0;
                for (; k + 4 <= taps_; k += 4) for (int c = 0; c < 4; ++c) s[c] += h[(k + c) * up_] * newest[-k - c];
                for (; k < taps_; ++k) s[0] += h[k * up_] * newest[-k];
                out.push_back(s[0] + s[1] + s[2] + s[3]);
            }
            next_ -= up_;
        }
    }
    double latency() const { return double(ZEROS) * std::max(up_, down_) / up_; }     // in samples going in
private:
    static constexpr int ZEROS = 16;
    static double bessel(double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= x / (2 * k); s += t * t; } return s; }
    int up_, down_, taps_ = 0, at_ = 0, next_ = 0;
    std::vector<float> h_, past_;
};
