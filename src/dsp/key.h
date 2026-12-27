// Finds the key of a song from its sound.
#pragma once
#include <array>
#include <vector>

struct KeyGuess {
    int root = -1, minor = 0;                   // root 0 = C; -1 = can't tell
    float sure = 0;                             // 0..1. Never counts the relative key as a rival: it has the same notes
};

class KeyFinder {
public:
    KeyFinder();
    void push(const float* mono, int n);        // 48 kHz
    float heard() const { return heard_; }      // seconds of music so far, without the silence
    KeyGuess guess() const;
private:
    void look();
    static constexpr int DOWN = 4, FRAME = 8192, HOP = 2048, FINE = 120;
    std::array<float, 32> taps_{}, recent_{};
    std::vector<float> slow_;                   // the last FRAME samples at 12 kHz, a ring
    std::array<double, FINE> notes_{};          // how much of each pitch, in steps of 10 cents, octaves folded
    long long count_ = 0, slow_count_ = 0;
    float heard_ = 0;
};
