// The arithmetic around an HSVC voice's network. begin() makes the raw sound, a buzz and noise, and describes it for the
// network; finish() shapes that sound with the filters the network gives. Remembers everything needed to go on without a seam.
#pragma once
#include <memory>
#include <vector>
#include "voice/hsvc_hear.h"

class HsvcSinger {
public:
    static constexpr int DELAY = 2280;     // samples: the sound comes this much after what it was made from
    static constexpr int PROSODY = 19, BANDS = 128, SOURCES = 3, FILTERS = 13, FILTER_BANDS = 256;
    HsvcSinger();
    ~HsvcSinger();
    void restart();
    struct Input { std::vector<float> prosody, source; };                   // [steps][19] and [3][128][2 steps]
    // One pitch, sureness and loudness per 10 ms, and 480 random numbers (normal) for each
    Input begin(const std::vector<float>& hz, const std::vector<float>& sure, const std::vector<Loud>&, const std::vector<float>& noise);
    std::vector<float> finish(const float* filters);                        // [13][256][2 steps]; gives 480 samples per step
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};
