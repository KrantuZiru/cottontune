// Changes the voice while it is sung. A worker thread turns it into the new voice one chunk at a time; the sound
// itself never waits. If a chunk isn't ready when it is needed, there is silence, never the real voice.
#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "dsp/params.h"

struct Converter {
    virtual ~Converter() = default;
    // 1 s of past sound and the new chunk at 16 kHz, with a pitch for every 10 ms (0 = not singing). Returns the
    // chunk in the new voice, with 40 ms before it for joining, at rate(). May throw std::runtime_error.
    virtual std::vector<float> convert(const std::vector<float>& audio_16k, const std::vector<float>& pitch_hz) = 0;
    virtual int rate() const = 0;

    // Some voices remember what they sang, so their chunks follow each other without joining. They use sing() instead
    struct Flow { int chunk_ms, ahead_ms, past_ms; double behind_ms; };        // behind: how much later its sound is than what it heard
    struct Step { float hz, times; bool exact; };                              // what the app heard, as VoiceStage::Pitch
    virtual std::optional<Flow> flow() const { return {}; }
    // The past, the chunk and what is ahead at 48 kHz, with one step per 10 ms of the chunk. Gives a chunk at 48 kHz.
    // `afresh` when it doesn't follow the last one
    virtual std::vector<float> sing(const std::vector<float>& audio_48k, const std::vector<Step>&, bool afresh);
};

class VoiceStage {
public:
    enum State { off, loading, ready, failed };
    // How the sound is cut up. A model hears 1 s and `model_ms` more, and gives the last `model_ms` + 40 ms of that. To let
    // it hear further than the sound it is asked for, a longer model is used, and its newest sound isn't played.
    struct Cut { int chunk_ms, ahead_ms, model_ms; operator int() const { return model_ms; } };
    using Loader = std::function<std::unique_ptr<Converter>(Cut)>;             // runs on the worker; throws with a reason
    explicit VoiceStage(const Params&);
    ~VoiceStage();

    void choose(Loader);                  // from now on the real voice is silent
    void clear();                         // back to the real voice
    State state() const;
    std::string error() const;            // why it failed, in plain words
    int late_chunks() const;

    void restart();                       // forget all sound. Only while no thread is in process()

    // For the thread that makes the sound
    bool chosen() const;
    struct Pitch {
        float hz;                         // what is sung, or 0
        float times = 1;                  // how much higher the new voice should be
        bool exact = false;               // hz * times is a note to hit, so it is only corrected if it was misheard
    };
    void process(const float* in, int n, Pitch, float* out);    // 48 kHz
    float hz() const;                     // the pitch of what process() just gave
    float delay_ms() const;

    void settle();                        // for tests: waits until the worker has nothing left to do
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};
