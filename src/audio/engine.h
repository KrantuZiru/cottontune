// Joins the mic, the effects, the cable and "Hear myself", and keeps them running.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "audio/backend.h"
#include "dsp/chain.h"
#include "voice/stage.h"

struct Status {
    enum State { off, running, recovering };
    float in_db = -100, out_db = -100;     // highest level since the last call
    float delay_ms = 0, monitor_delay_ms = 0;
    float voice_shift = 0;                 // piano keys between your voice and the new one
    State state = off;
    int dropouts = 0;                      // all of them, including these:
    float cable_reserve_ms = 0;            // sound kept waiting at the cable
    int mic_gaps = 0, cable_gaps = 0, headset_gaps = 0;
};

struct Event {
    enum Kind { devices, lost, error } kind;
    enum Role { mic, cable, monitor } role;
    std::string text;                      // device id for lost, a reason for error
};

class Engine {
public:
    explicit Engine(std::unique_ptr<Backend>);
    ~Engine();
    Params params;
    std::vector<Device> devices(bool output);
    void route(std::string mic, std::string cable, std::string monitor, float mic_gain_db = 0);   // "" = none
    void start();
    void stop();
    Status status();
    std::vector<Event> events();
    VoiceStage& voice();
    struct Sung { float before = 0, after = 0; };      // Hz: as sung, and as autotune or the new voice makes it. 0 = none
    std::vector<Sung> sung();              // one every 10 ms since the last call

    // Listening to another program, to find a song's key. Has nothing to do with the voice.
    std::vector<Program> programs();
    bool hear(const std::string& program, std::string& error);     // "" = every program but this one
    void stop_hearing();
    bool hearing() const;                  // false once the program has closed
    std::vector<float> song();             // its sound since the last call, mono at 48 kHz
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};
