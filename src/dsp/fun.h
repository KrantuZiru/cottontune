// A phone line and a slow wobble, in stereo. Switched off, they leave every sample as it was.
#pragma once
#include <vector>
#include "dsp/clean.h"
#include "dsp/params.h"

// Keeps only the sound between two frequencies, and overdrives it a little.
class Phone {
public:
    void read(const Params& p) {                         // once per block of 64
        want_ = p.on(P::phone_on);
        if (!want_ && mix_.value() == 0) return;
        const float low = low_.next(p.get(P::phone_low)), high = high_.next(std::max(p.get(P::phone_high), p.get(P::phone_low) * 1.5f));
        const float crunch = crunch_.next(p.get(P::phone_crunch));
        for (auto& s : side_) {
            s.low[0].lowcut(low, 0.54f); s.low[1].lowcut(low, 1.31f);            // together 24 dB an octave, flat until then
            s.high[0].lowpass(high, 0.54f); s.high[1].lowpass(high, 1.31f);
            s.last.lowpass(std::min(high * 1.5f, 16000.0f));
        }
        to_drive_ = 1 + 24 * crunch * crunch;
        const float loud = 0.12f;                        // singing keeps its level
        to_gain_ = loud / std::tanh(to_drive_ * loud);
        to_rough_ = std::min(1.0f, crunch * 20);
    }
    void next(float& l, float& r) {
        if (!want_ && mix_.value() == 0) return;
        const float m = mix_.next(want_ ? 1.0f : 0.0f);
        ease(drive_, to_drive_);
        ease(gain_, to_gain_);
        ease(rough_, to_rough_);
        float* io[2] = {&l, &r};
        for (int c = 0; c < 2; ++c) {
            Side& s = side_[c];
            float x = s.high[1](s.high[0](s.low[1](s.low[0](*io[c]))));
            x += rough_ * (s.last(std::tanh(drive_ * x) * gain_) - x);
            *io[c] += m * (x - *io[c]);
        }
    }
private:
    struct Side { Filter low[2], high[2], last; };
    Side side_[2];
    Fade mix_{20};
    Glide low_{20.0f / 64}, high_{20.0f / 64}, crunch_{20.0f / 64};
    float drive_ = 1, gain_ = 1, rough_ = 0, to_drive_ = 1, to_gain_ = 1, to_rough_ = 0;
    bool want_ = false;
};

// Moves the pitch slowly up and down, as if through water.
class Wobble {
public:
    Wobble() : line_(2 * SIZE, 0.0f) {}
    void read(const Params& p) {
        want_ = p.on(P::wobble_on) ? p.get(P::wobble_ms) * RATE / 1000 : 0;
        turn_ = p.get(P::wobble_hz) / RATE;
    }
    void next(float& l, float& r) {
        line_[2 * size_t(at_)] = l;
        line_[2 * size_t(at_) + 1] = r;
        const float depth = depth_.next(want_);
        if (depth > 0.001f) {
            const float back = depth * 0.5f * (1 - std::cos(6.2831853f * phase_));
            const int whole = int(back);
            const float t = back - float(whole);
            for (int c = 0; c < 2; ++c) {
                const float a = line_[size_t(2 * ((at_ - whole) & (SIZE - 1)) + c)], b = line_[size_t(2 * ((at_ - whole - 1) & (SIZE - 1)) + c)];
                (c ? r : l) = a + t * (b - a);
            }
            phase_ += turn_;
            if (phase_ >= 1) phase_ -= 1;
        } else phase_ = 0;                               // starts from no delay at all
        at_ = (at_ + 1) & (SIZE - 1);
    }
private:
    static constexpr int SIZE = 1024;
    std::vector<float> line_;
    Glide depth_{150};
    float want_ = 0, turn_ = 0, phase_ = 0;
    int at_ = 0;
};
