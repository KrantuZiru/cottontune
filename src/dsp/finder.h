// Tells singing and speech from key presses, clicks and desk bumps, which are just as loud. A voice has a pitch and
// overtones for at least 50 ms. Something struck has no pitch, or a dull one that starts to die away at once.
#pragma once
#include "dsp/clean.h"

class VoiceFinder {
public:
    VoiceFinder() { for (Filter& f : above_) f.lowcut(450); }

    // How much of the new voice to let through, for sound that comes out `late_ms` after it was sung. That is
    // longer than it takes to be sure, so a word is heard from its start. x is the mic before the gate.
    void process(const float* x, int n, float hz, float late_ms, float* gain) {
        for (int i = 0; i < n; ++i) {
            const float high = above_[1](above_[0](x[i]));
            all_ += double(x[i]) * x[i];
            overtones_ += double(high) * high;
            if (++count_ == FRAME) {
                if (look(hz)) {
                    if (now_ >= until_) from_ = now_ + std::max(0, int((late_ms - BEFORE_MS) * MS));
                    until_ = now_ + int64_t((late_ms + AFTER_MS) * MS);
                }
                count_ = 0;
                all_ = overtones_ = 0;
            }
            gain[i] = fade_.next(now_ >= from_ && now_ < until_ ? 1.0f : 0.0f);
            ++now_;
        }
    }
private:
    static constexpr int MS = 48, FRAME = 10 * MS;
    static constexpr float BEFORE_MS = 130;      // 70 ms to be sure, and 60 ms for a "t" or "k" before the first vowel
    static constexpr float AFTER_MS = 250;       // for an "s" at the end, and short gaps between words
    static float db(double energy) { return float(10 * std::log10(energy + 1e-12)); }

    // Counts frames in a row that hold their loudness as a voice does
    struct Run {
        float drop, fading;                      // dB: how far below the loudest it may be, and how much it may fall per frame
        int need;
        int n = 0;
        float loudest = -200;
        bool next(bool voice, bool pitched, float loud) {
            if (voice) {
                loudest = std::max(loudest - fading, loud);
                if (loud > loudest - drop) return ++n >= need;
            }
            n = 0;
            loudest = pitched ? std::max(loud, loudest - 0.4f) : std::max(-200.0f, loudest - 1.5f);
            return false;
        }
    };
    bool look(float hz) {
        // The room's own hiss isn't overtones. Falls to quiet moments fast and rises slowly, so singing hardly moves it
        const float high = db(overtones_);
        if (hiss_ > 100) hiss_ = high;
        hiss_ += std::clamp(high - hiss_, -1.0f, 0.015f);
        const float share = db(std::max(0.0, overtones_ - 2 * std::pow(10.0, hiss_ / 10))) - db(all_);
        const float loud = db(2 * all_ / FRAME);
        const bool pitched = hz > 0 && loud > -50;
        const bool sung = sung_.next(pitched && share > -22, pitched, loud), hummed = hummed_.next(pitched, pitched, loud);
        return sung || hummed;
    }
    Filter above_[2];
    // Measured on 22 minutes of singing and 3240 made-up noises, none of which got in
    Run sung_{8, 0.4f, 5}, hummed_{1.5f, 0, 10};
    Fade fade_{10};
    double all_ = 0, overtones_ = 0;
    float hiss_ = 200;                           // not known yet
    int count_ = 0;
    int64_t now_ = 0, from_ = 0, until_ = 0;
};
