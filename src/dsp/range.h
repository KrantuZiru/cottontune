// Keeps a new voice between two notes. It learns where your voice has been in the last few seconds and slides slowly
// to fit, so quick ups and downs stay as they are.
#pragma once
#include <algorithm>
#include "dsp/clean.h"
#include "dsp/pitch.h"

class RangeFollower {
public:
    explicit RangeFollower(float start = 0) : shift_(start) {}

    // How many keys to move the voice now. hz is the real voice, 0 = not talking; low and high are notes.
    float next(float hz, int n, float low, float high) {
        if (hz <= 0) return moved_;
        const float note = hz_to_midi(hz);
        if (heard_ == 0) usual_ = note;
        heard_ = std::min(heard_ + float(n) / RATE, SECONDS);        // quick to learn at first
        usual_ += std::clamp(note - usual_, -7.0f, 7.0f) * std::min(1.0f, float(n) / RATE / std::max(heard_, 0.3f));
        // The usual note may be anywhere in the middle third, so a change of mood is heard and only a big one is followed
        const float middle = (low + high) / 2, room = (high - low) / 6;
        shift_ = std::clamp(shift_, middle - room - usual_, middle + room - usual_);
        float to = note + shift_;
        if (to > high) to = high + (to - high) / 3;                  // shouts and growls go a little beyond
        if (to < low) to = low + (to - low) / 3;
        return moved_ = to - note;
    }
    float shift() const { return shift_; }
private:
    static constexpr float SECONDS = 3;
    float shift_, moved_ = shift_, usual_ = 0, heard_ = 0;
};
