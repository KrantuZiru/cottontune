// Clean-up effects. Each works one sample at a time at 48 kHz.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

inline constexpr float RATE = 48000.0f;
inline float db_to_gain(float db) { return std::pow(10.0f, db / 20); }

// Moves to its target in a straight line and lands on it exactly.
class Fade {
public:
    explicit Fade(float ms = 20, float start = 0) : step_(1000 / (ms * RATE)), v_(start) {}
    float next(float target) {
        if (v_ < target) v_ = std::min(target, v_ + step_);
        else if (v_ > target) v_ = std::max(target, v_ - step_);
        return v_;
    }
    float value() const { return v_; }
private:
    float step_, v_;
};

// Follows its target smoothly, for gains and mixes.
class Glide {
public:
    explicit Glide(float ms = 20) : k_(1 - std::exp(-1000 / (ms * RATE))) {}
    float next(float target) {
        if (!started_) { v_ = target; started_ = true; }
        v_ += k_ * (target - v_);
        if (std::abs(target - v_) < 1e-6f) v_ = target;
        return v_;
    }
    float value() const { return v_; }
private:
    float k_, v_ = 0;
    bool started_ = false;
};

// Never lets the output pass the ceiling. Looks ahead 1.5 ms, so it turns down before a peak arrives.
class Limiter {
public:
    static constexpr int DELAY = 72;
    static constexpr float CEILING = 0.891f;  // -1 dBFS
    Limiter() { box_.fill(1); }
    void process(float& l, float& r) {
        const float pk = std::max(std::abs(l), std::abs(r));
        const float want = pk > CEILING ? CEILING / pk : 1.0f;
        // smallest gain wanted over the last N samples
        if (count_ && t_ - lows_[head_].at >= unsigned(N)) { head_ = (head_ + 1) % N; --count_; }
        while (count_ && lows_[(head_ + count_ - 1) % N].gain >= want) --count_;
        lows_[(head_ + count_) % N] = {want, t_};
        ++count_;
        const float low = lows_[head_].gain;
        gain_ = std::min(low, gain_ + (1 - gain_) * release_);
        // average over the same N samples: smooth, and never above the gain a peak needs
        sum_ += double(gain_) - box_[avg_];
        box_[avg_] = gain_;
        if (++avg_ == N) avg_ = 0;
        const float g = float(sum_ / N);
        const float dl = dl_[pos_], dr = dr_[pos_];
        dl_[pos_] = l; dr_[pos_] = r;
        if (++pos_ == DELAY) pos_ = 0;
        ++t_;
        l = std::clamp(dl * g, -CEILING, CEILING);
        r = std::clamp(dr * g, -CEILING, CEILING);
    }
private:
    static constexpr int N = DELAY + 1;
    struct Low { float gain; unsigned at; };
    std::array<Low, N> lows_{};
    std::array<float, N> box_{};
    std::array<float, DELAY> dl_{}, dr_{};
    int head_ = 0, count_ = 0, pos_ = 0, avg_ = 0;
    unsigned t_ = 0;
    double sum_ = N;
    float gain_ = 1;
    float release_ = 1 - std::exp(-1000 / (80 * RATE));
};

// A second-order filter that stays smooth while its settings move.
class Filter {
public:
    void lowcut(float hz, float q = 0.7071f) { shape(hz, 1 / q); m0_ = 1; m1_ = -k_; m2_ = -1; }
    void lowpass(float hz, float q = 0.7071f) { shape(hz, 1 / q); m0_ = 0; m1_ = 0; m2_ = 1; }
    void band(float hz, float q) { shape(hz, 1 / q); m0_ = 0; m1_ = k_; m2_ = 0; }      // 0 dB in the middle
    void bell(float hz, float q, float db) {
        const float a = std::pow(10.0f, db / 40);
        shape(hz, 1 / (q * a));
        m0_ = 1; m1_ = k_ * (a * a - 1); m2_ = 0;
    }
    void low_shelf(float hz, float db) {
        const float a = std::pow(10.0f, db / 40);
        shape(hz, 1.4142f, 1 / std::sqrt(a));
        m0_ = 1; m1_ = k_ * (a - 1); m2_ = a * a - 1;
    }
    void high_shelf(float hz, float db) {
        const float a = std::pow(10.0f, db / 40);
        shape(hz, 1.4142f, std::sqrt(a));
        m0_ = a * a; m1_ = k_ * (1 - a) * a; m2_ = 1 - a * a;
    }
    float operator()(float x) {
        const float v3 = x - s2_;
        const float v1 = a1_ * s1_ + a2_ * v3;
        const float v2 = s2_ + a2_ * s1_ + a3_ * v3;
        s1_ = 2 * v1 - s1_;
        s2_ = 2 * v2 - s2_;
        return m0_ * x + m1_ * v1 + m2_ * v2;
    }
private:
    void shape(float hz, float k, float scale = 1) {
        const float g = std::tan(3.14159265f * std::min(hz, 0.45f * RATE) / RATE) * scale;
        k_ = k;
        a1_ = 1 / (1 + g * (g + k));
        a2_ = g * a1_;
        a3_ = g * a2_;
    }
    float k_ = 1, a1_ = 1, a2_ = 0, a3_ = 0, m0_ = 1, m1_ = 0, m2_ = 0, s1_ = 0, s2_ = 0;
};

// Loudness follower: quick to rise, slower to fall. Works on peaks, so a sine reads as its peak level.
class Follower {
public:
    Follower(float attack_ms, float release_ms) : up_(1 - std::exp(-1000 / (attack_ms * RATE))), down_(1 - std::exp(-1000 / (release_ms * RATE))) {}
    float next(float x) {
        x = std::abs(x);
        hold_ = std::max(x, hold_ * 0.9985f);            // bridges the gaps between peaks of low notes
        v_ += (hold_ > v_ ? up_ : down_) * (hold_ - v_);
        return v_;
    }
    float value() const { return v_; }
private:
    float up_, down_, hold_ = 0, v_ = 0;
};
inline float level(float x) { return 20 * std::log10(x + 1e-9f); }

// Turns the background down between phrases.
class Gate {
public:
    // how long it waits before it closes, how fast it then does, and how much still gets through
    explicit Gate(float wait_s = 0.08f, float closing = 0.0004f, float floor = 0.015f) : wait_(int(RATE * wait_s)), closing_(closing), floor_(floor), gain_(floor) {}
    float next(float x, float threshold_db) { return x * gain(x, threshold_db); }
    float gain(float x, float threshold_db) {
        const float now = level(env_.next(x));
        // The room's own noise: falls to quiet moments fast and rises slowly, so singing hardly moves it. If the
        // room is about as loud as the threshold, the gate would flicker, so it moves up to 12 dB out of the way.
        room_ += std::clamp(now - room_, -20 / RATE, 1.5f / RATE);
        threshold_db = std::clamp(room_ + 10, threshold_db, threshold_db + 12);
        if (now > threshold_db) { open_ = true; held_ = 0; }
        else if (now < threshold_db - 4 && ++held_ > wait_) open_ = false;
        gain_ += (open_ ? 0.02f : closing_) * ((open_ ? 1.0f : floor_) - gain_);
        return gain_;
    }
private:
    int wait_;
    float closing_, floor_;
    Follower env_{0.3f, 30};
    bool open_ = false;
    int held_ = 0;
    float gain_, room_ = -60;
};

// Settings that are worked out once per block of 64 samples, moved in a smooth line instead of in steps.
inline void ease(float& v, float to) { v += 0.03f * (to - v); }

// Evens out loud and quiet notes. One amount sets threshold, ratio and make-up together.
class Compressor {
public:
    void amount(float a) {
        to_threshold_ = -30 * a;
        to_slope_ = 1 - 1 / (1 + 3 * a);
    }
    float next(float x) {
        ease(threshold_, to_threshold_);
        ease(slope_, to_slope_);
        return x * db_to_gain(0.8f * cut(-12) - cut(level(env_.next(x))));
    }
private:
    float cut(float db) const {                          // with a 6 dB soft knee
        const float over = db - threshold_;
        if (over <= -3) return 0;
        return slope_ * (over >= 3 ? over : (over + 3) * (over + 3) / 12);
    }
    Follower env_{8, 120};
    float threshold_ = 0, slope_ = 0, to_threshold_ = 0, to_slope_ = 0;
};

// Softens harsh "s" sounds by turning down only the 5-9 kHz band.
class DeEsser {
public:
    DeEsser() { band_.band(6700, 1.3f); }
    float next(float x, float amount) {
        const float s = band_(x);
        const float over = std::max(0.0f, level(env_.next(s)) + 30);
        return x - s * (1 - db_to_gain(-std::min(14.0f, over * 0.7f) * amount));
    }
private:
    Filter band_;
    Follower env_{1, 40};
};

// Gentle saturation, run at twice the rate so new harmonics don't fold back as false notes.
class Warmth {
public:
    static constexpr int DELAY = 15;                     // samples, also when switched off
    Warmth() {
        double sum = 0;
        for (int i = 0; i < TAPS; ++i) {                 // windowed-sinc low-pass at a quarter of the doubled rate
            const double n = i - (TAPS - 1) / 2.0, w = 0.42 + 0.5 * std::cos(2 * PI_ * n / (TAPS + 1)) + 0.08 * std::cos(4 * PI_ * n / (TAPS + 1));
            taps_[size_t(i)] = float((n == 0 ? 0.5 : std::sin(PI_ * n / 2) / (PI_ * n)) * w);
            sum += taps_[size_t(i)];
        }
        for (auto& t : taps_) t = float(t / sum);
        amount(0);
        drive_ = to_drive_; gain_ = to_gain_;
    }
    void amount(float a) {
        to_drive_ = 0.5f + 3.5f * a;
        to_bias_ = 0.15f * a;
        double part = 0;                                 // keep a normal singing level unchanged
        for (int i = 0; i < 32; ++i) { const double s = std::sin(2 * PI_ * (i + 0.5) / 32); part += s * std::tanh(to_drive_ * 0.25 * s + to_bias_); }
        to_gain_ = float(0.25 / (part / 16));
    }
    float next(float x, float mix) {
        dry_[size_t(at_)] = x;
        const float dry = dry_[size_t((at_ + 32 - DELAY) % 32)];
        at_ = (at_ + 1) % 32;
        ease(drive_, to_drive_);
        ease(bias_, to_bias_);
        ease(gain_, to_gain_);
        const float offset = std::tanh(bias_);
        float y = 0;
        for (int half = 0; half < 2; ++half) {
            push(up_, up_at_, half ? 0.0f : 2 * x);
            const float shaped = std::tanh(drive_ * fir(up_, up_at_) + bias_) - offset;
            push(down_, down_at_, shaped);
            if (!half) y = fir(down_, down_at_);
        }
        dc_ += 0.0013f * (y - dc_);
        return dry + mix * ((y - dc_) * gain_ - dry);
    }
private:
    static constexpr double PI_ = 3.14159265358979323846;
    static constexpr int TAPS = 31;
    using Line = std::array<float, 2 * TAPS>;            // written twice, so any 31 in a row are contiguous
    static void push(Line& l, int& at, float x) { at = (at + 1) % TAPS; l[size_t(at)] = l[size_t(at + TAPS)] = x; }
    float fir(const Line& l, int at) const { float s = 0; for (int i = 0; i < TAPS; ++i) s += taps_[size_t(i)] * l[size_t(at + 1 + i)]; return s; }
    std::array<float, TAPS> taps_{};
    Line up_{}, down_{};
    int up_at_ = 0, down_at_ = 0, at_ = 0;
    std::array<float, 32> dry_{};
    float drive_ = 1, bias_ = 0, gain_ = 1, to_drive_ = 1, to_bias_ = 0, to_gain_ = 1, dc_ = 0;
};
