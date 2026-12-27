// What an HSVC voice needs to know about the singing: how loud and how high every 10 ms is.
#pragma once
#include <vector>

struct Loud { float all, high; };          // in dB: the whole sound, and above 3 kHz

// Loudness of step i of 48 kHz sound. Looks at 480 samples before the step and 720 from its start; what is outside counts as silence
Loud loudness(const std::vector<float>& x, int step);

struct Heard { std::vector<float> hz, sure; };      // hz: 0 when not singing. sure: 0..1

// The pitch listener gives 360 numbers for each step
Heard pitch_from(const float* salience, int steps);

// Leaves out pitches heard in background noise and very short ones, and fills gaps of up to 20 ms
void clean(Heard&, const std::vector<Loud>&);

// HSVC expects a certain loudness. This finds how much louder the singing must be, and follows slowly
class LoudnessFollower {
public:
    float next(const std::vector<Loud>&, const std::vector<float>& hz);      // the new steps; gives dB to add
private:
    std::vector<float> sung_;              // the newest 10 s of singing
    size_t at_ = 0;
    float gain_ = 0;
    bool known_ = false;
};
