// The whole effect chain: mono voice in, stereo for the cable and for "Hear myself" out.
#pragma once
#include <memory>
#include "dsp/params.h"

class VoiceStage;

class Chain {
public:
    explicit Chain(const Params&, VoiceStage* = nullptr);     // the stage changes the voice for the cable
    ~Chain();
    // 48 kHz. Any block size gives the same result. Outputs are interleaved left/right.
    void process(const float* in, int n, float* main_lr, float* monitor_lr);
    float sung_hz() const;           // the pitch before autotune, 0 = not singing. Only for the thread that calls process()
    float tuned_hz() const;          // what autotune, or the new voice, makes of it. Same thread
    float voice_shift() const;       // how many piano keys the new voice is above your own now
    float delay_ms() const;          // what the cable hears
    float monitor_delay_ms() const;  // what "Hear myself" hears
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};
