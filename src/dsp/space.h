// Echo and reverb, in stereo.
#pragma once
#include <vector>
#include "dsp/clean.h"

// Notices when nothing has been heard for a while, so a tail can end in true silence and cost nothing.
class Rest {
public:
    explicit Rest(float seconds) : limit_(int(seconds * RATE)) {}
    bool asleep(float in) {
        if (std::abs(in) > 1e-6f) quiet_ = 0;
        return quiet_ >= limit_;
    }
    bool just_fell_asleep(float out) {
        if (std::abs(out) > 1e-6f) { quiet_ = 0; return false; }
        return ++quiet_ == limit_;
    }
private:
    int limit_, quiet_ = 0;
};

class Echo {
public:
    Echo() : line_(2 * SIZE, 0.0f) { for (auto& t : tone_) t.lowpass(6000); }
    void next(float& l, float& r, float ms, float repeat, float mix) {
        const float in = std::max(std::abs(l), std::abs(r));
        const bool asleep = rest_.asleep(in);
        const float m = mix_.next(mix), again = repeat_.next(repeat);
        if (asleep) return;
        const int want = std::clamp(int(ms * RATE / 1000), 1, SIZE - 1);
        if (fade_ >= 1 && want != now_) { old_ = now_; now_ = want; fade_ = 0; }     // blend to the new time
        fade_ = std::min(1.0f, fade_ + 1 / (0.05f * RATE));
        float* io[2] = {&l, &r};
        float top = 0;
        for (int c = 0; c < 2; ++c) {
            const float a = line_[at(now_, c)], b = line_[at(old_, c)];
            const float wet = b + fade_ * (a - b);
            line_[at(0, c)] = *io[c] + tone_[c](wet) * again;
            top = std::max(top, std::abs(wet));
            *io[c] += wet * m;
        }
        pos_ = (pos_ + 1) & (SIZE - 1);
        if (rest_.just_fell_asleep(std::max(top, in))) clear();
    }
    void clear() { std::fill(line_.begin(), line_.end(), 0.0f); }
private:
    static constexpr int SIZE = 1 << 16;
    size_t at(int back, int c) const { return size_t(((pos_ - back) & (SIZE - 1)) * 2 + c); }
    std::vector<float> line_;
    Filter tone_[2];
    Glide mix_{20}, repeat_{20};
    Rest rest_{1.0f};
    int pos_ = 0, now_ = 14400, old_ = 14400;
    float fade_ = 1;
};

// Eight delay lines feeding each other. Size sets how long the tail lasts: 0.6 to 3 seconds.
class Reverb {
public:
    Reverb() : pre_(PRE, 0.0f) {
        for (int i = 0; i < N; ++i) lines_[size_t(i)].assign(size_t(LENGTH[i]), 0.0f);
        for (int i = 0; i < D; ++i) spread_[size_t(i)].assign(size_t(DIFFUSE[i]), 0.0f);
        cut_.lowcut(200);
        size(0.5f);
    }
    void size(float s) {                                 // once per block
        if (s == size_) return;
        size_ = s;
        const float t60 = 0.6f * std::pow(5.0f, s);
        float power = 0;
        for (int i = 0; i < N; ++i) {
            const float low = std::pow(10.0f, -3 * float(LENGTH[i]) / (t60 * RATE));
            const float high = std::pow(10.0f, -3 * float(LENGTH[i]) / (t60 * 0.45f * RATE));   // highs fade sooner, as in a room
            const float r = high / low;                  // one-pole filter with these gains at 0 Hz and at the top
            pole_[size_t(i)] = (1 - r) / (1 + r) * 0.6f;
            gain_[size_t(i)] = low;
            power += low * low / N;
        }
        feed_ = 0.36f * std::sqrt(1 - power);
    }
    void next(float& l, float& r, float mix) {
        const float in = std::max(std::abs(l), std::abs(r));
        const float m = mix_.next(mix);
        if (rest_.asleep(in)) return;
        float x = cut_(0.5f * (l + r));
        std::swap(x, pre_[size_t(pre_at_)]);
        pre_at_ = (pre_at_ + 1) % PRE;
        for (int i = 0; i < D; ++i) {                    // smear the start so single echoes are not heard
            auto& buf = spread_[size_t(i)];
            auto& at = spread_at_[size_t(i)];
            const float old = buf[size_t(at)], y = old - 0.62f * x;
            buf[size_t(at)] = x + 0.62f * y;
            at = (at + 1) % DIFFUSE[i];
            x = y;
        }
        float out[N], sum = 0, top = 0;
        for (int i = 0; i < N; ++i) {
            const size_t k = size_t(i);
            const float d = lines_[k][size_t(at_[k])];
            state_[k] = d * (1 - pole_[k]) + state_[k] * pole_[k];
            out[i] = state_[k] * gain_[k];
            sum += out[i];
            top = std::max(top, std::abs(d));
        }
        for (int i = 0; i < N; ++i) {
            const size_t k = size_t(i);
            lines_[k][size_t(at_[k])] = out[i] - sum * (2.0f / N) + x * feed_ * (i & 1 ? -1.0f : 1.0f);
            at_[k] = (at_[k] + 1) % LENGTH[i];
        }
        const float both = out[0] - out[1] + out[2] + out[3];     // heard on both sides, so mono keeps it
        const float side = out[4] - out[5] + out[6] - out[7];
        l += m * (1.1f * both + 0.8f * side);
        r += m * (1.1f * both - 0.8f * side);
        if (rest_.just_fell_asleep(std::max(top, in))) clear();
    }
    void clear() {
        for (auto& v : lines_) std::fill(v.begin(), v.end(), 0.0f);
        for (auto& v : spread_) std::fill(v.begin(), v.end(), 0.0f);
        std::fill(pre_.begin(), pre_.end(), 0.0f);
        state_.fill(0);
    }
private:
    static constexpr int N = 8, D = 4, PRE = 720;        // 15 ms before the room answers
    static constexpr int LENGTH[N] = {1187, 1409, 1657, 1907, 2203, 2473, 2791, 3109};
    static constexpr int DIFFUSE[D] = {149, 211, 367, 541};
    std::vector<float> pre_;
    std::array<std::vector<float>, N> lines_;
    std::array<std::vector<float>, D> spread_;
    std::array<int, N> at_{};
    std::array<int, D> spread_at_{};
    std::array<float, N> pole_{}, gain_{}, state_{};
    Filter cut_;
    Glide mix_{20};
    Rest rest_{0.5f};
    int pre_at_ = 0;
    float size_ = -1, feed_ = 0;
};
