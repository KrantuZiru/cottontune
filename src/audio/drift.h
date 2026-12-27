// Passes sound between two devices whose clocks never quite agree. One thread pushes, another pulls.
// It keeps track of how old the sound being read is, counting what the giving device has collected but not
// handed over yet, and speeds up or slows down by a hair (at most 0.5%) to hold that age steady.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

class DriftBuffer {
public:
    DriftBuffer(double rate_in, double rate_out, int target_frames, int channels = 1, bool follow = true)
        : rate_in_(rate_in), rate_out_(rate_out), target_(target_frames), base_(target_frames), ch_(channels), primed_(!follow),
          size_(size_t(1) << 16), ring_(size_ * size_t(channels), 0.0f), last_(size_t(channels), 0.0f),
          max_target_(target_frames + rate_in * 0.030) {}
    // follow = false: both sides share one clock, so it only changes the rate.
    unsigned tag = 0;                                        // tells apart buffers used one after another

    void push(const float* x, int frames, double now_ms = 0) {
        const int64_t w = written_.load(std::memory_order_relaxed);
        if (w + frames - read_.load(std::memory_order_acquire) > int64_t(size_) - 8) return;  // reader has stalled
        for (int i = 0; i < frames; ++i)
            for (int c = 0; c < ch_; ++c) ring_[at(w + i, c)] = x[i * ch_ + c];
        pushed_at_.store(now_ms, std::memory_order_release);
        written_.store(w + frames, std::memory_order_release);
    }

    // How many output frames can be pulled right now without running dry.
    int ready() const {
        const double have = double(written_.load(std::memory_order_acquire) - pos_) - frac_ - 3;
        return have <= 0 ? 0 : int(have * rate_out_ / rate_in_);
    }

    // Call once per device callback, before the pulls that fill it.
    void begin_pull(int frames, double now_ms) {
        const int64_t w = written_.load(std::memory_order_acquire);
        if (w == 2) return;                                  // nothing has arrived yet
        const double since = std::clamp(now_ms - pushed_at_.load(std::memory_order_acquire), 0.0, 50.0);
        double age = double(w - pos_) - frac_ + since * rate_in_ / 1000;
        if (!primed_ || age > target_ + rate_in_ * 0.12) {   // starting, or held up: skip any backlog
            // Sound that is due but not delivered can't be played, so wait until enough is really here.
            if (age < target_ || target_ - since * rate_in_ / 1000 < frames * rate_in_ / rate_out_ + 4) {
                if (primed_) dry();
                return;
            }
            pos_ += int64_t(age - target_);
            primed_ = true;
            fade_ = 0;
            average_ = age = target_;
            spare_ = 1e9;
            calm_ = 0;
        }
        settle(frames);
        average_ += (1 - std::exp(-frames / rate_out_)) * (age - average_);
        const double off = (average_ - target_) / rate_in_;      // seconds too old
        learned_ = std::clamp(learned_ + off * frames / rate_out_ / 64, -0.002, 0.002);   // how far the clocks disagree
        step_ = rate_in_ / rate_out_ * (1 + std::clamp(off / 4 + learned_, -0.005, 0.005));
        level_.store(float(average_ / rate_in_ * 1000), std::memory_order_relaxed);
    }

    void pull(float* out, int frames) {
        const int64_t w = written_.load(std::memory_order_acquire);
        if (!primed_) { rest(out, frames); return; }
        const double step = step_;
        for (int i = 0; i < frames; ++i) {
            if (pos_ + 2 >= w) {                             // ran dry
                dry();
                rest(out + i * ch_, frames - i);
                break;
            }
            const float t = float(frac_);
            fade_ = std::min(1.0f, fade_ + 1.0f / 96);
            for (int c = 0; c < ch_; ++c) {
                const float a = ring_[at(pos_ - 1, c)], b = ring_[at(pos_, c)], d = ring_[at(pos_ + 1, c)], e = ring_[at(pos_ + 2, c)];
                const float c1 = 0.5f * (d - a), c2 = a - 2.5f * b + 2 * d - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (b - d);
                const float y = ((c3 * t + c2) * t + c1) * t + b;
                last_[size_t(c)] = y * fade_ + last_[size_t(c)] * 0.95f * (1 - fade_);
                out[i * ch_ + c] = last_[size_t(c)];
            }
            frac_ += step;
            const int whole = int(frac_);
            pos_ += whole;
            frac_ -= whole;
        }
        spare_ = std::min(spare_, double(w - pos_));
        read_.store(pos_ - 2, std::memory_order_release);
    }

    // What this pair of devices has taught us, for the next buffer between them. Not while sound is running.
    struct Lesson { double extra = 0, wait = 10; };
    Lesson lesson() const { return {target_ - base_, wait_}; }
    void learn(Lesson l) { target_ = std::min(base_ + l.extra, max_target_); wait_ = l.wait; }

    int underruns() const { return underruns_.load(std::memory_order_relaxed); }
    float delay_ms() const { return level_.load(std::memory_order_relaxed); }

private:
    size_t at(int64_t i, int c) const { return (size_t(i) & (size_ - 1)) * size_t(ch_) + size_t(c); }
    void dry() {                                             // one more gap: keep a little more in hand from now on
        underruns_.fetch_add(1, std::memory_order_relaxed);
        target_ = std::min(target_ + rate_in_ * 0.002, max_target_);
        if (gave_back_) wait_ = std::min(wait_ * 6, 600.0);  // that was too soon, so be slower next time
        gave_back_ = false;
        primed_ = false;
    }
    void settle(int frames) {                                // give that extra back once it has gone unused for a while
        calm_ += frames / rate_out_;
        if (calm_ < wait_) return;
        const double unused = spare_ - rate_in_ * 0.0025;
        if (unused > 0 && target_ > base_) {
            target_ = std::max(base_, target_ - std::min(unused, rate_in_ * 0.001));
            gave_back_ = true;
        }
        spare_ = 1e9;
        calm_ = 0;
    }
    void rest(float* out, int frames) {                      // die away quietly instead of stopping dead
        for (int i = 0; i < frames; ++i)
            for (int c = 0; c < ch_; ++c) {
                auto& l = last_[size_t(c)];
                l *= 0.95f;
                if (std::abs(l) < 1e-7f) l = 0;
                out[i * ch_ + c] = l;
            }
    }

    double rate_in_, rate_out_, target_, base_;
    int ch_;
    bool primed_;
    size_t size_;
    std::vector<float> ring_;
    std::vector<float> last_;
    double max_target_;
    std::atomic<int64_t> written_{2}, read_{0};
    std::atomic<double> pushed_at_{0};
    std::atomic<int> underruns_{0};
    std::atomic<float> level_{0};
    // reader's side only
    int64_t pos_ = 2;
    double frac_ = 0, average_ = 0, learned_ = 0;
    double spare_ = 1e9, calm_ = 0;                          // least left after a read, and for how long
    double wait_ = 10;                                       // seconds of calm before giving any back
    bool gave_back_ = false;
    double step_ = rate_in_ / rate_out_;
    float fade_ = 0;
};
