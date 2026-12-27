// Pitch: hearing it, choosing the right note, and changing it while keeping the voice's own character.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

inline constexpr float LOWEST_HZ = 70, HIGHEST_HZ = 1200;

// Follows the pitch of one voice at 48 kHz. Any block size.
class PitchDetector {
public:
    PitchDetector();
    float process(const float* x, int n);       // the pitch now in Hz, or 0 for breath, consonants and silence
    float hz() const { return hz_; }
private:
    void look();
    static constexpr int DOWN = 4, HOP = 60, WINDOW = 180, LONGEST = 173, SHORTEST = 9;
    static constexpr int SLOW = 1024, FAST = 4096;
    std::array<float, SLOW> slow_{};            // 12 kHz, for finding the period
    std::array<float, FAST> fast_{};            // 48 kHz, for measuring it exactly
    std::array<float, 32> taps_{};
    int64_t count_ = 0;
    float hz_ = 0, doubt_ = 0;
};

// Moves pitch by overlapping single periods of the voice closer together or further apart (TD-PSOLA). The
// shape of each period is untouched, so vowels stay where they are.
class PitchShifter {
public:
    PitchShifter();
    // hz is the pitch of the input (0 = unvoiced, passed through); the output is at hz * ratio. size moves the
    // vowels: above 1 sounds like a smaller person, below 1 like a bigger one.
    void process(const float* x, float* y, int n, float hz, float ratio, float size = 1);
    static constexpr int DELAY = 1536;          // 32 ms: a little over two periods of the lowest voice
    int latency() const { return DELAY; }
private:
    struct Mark { double at; bool voiced; };
    void plan(float hz, float ratio, float size);           // fills the output for the next STEP samples
    void find_marks(float hz);
    double first_mark(double last, double period) const;
    double match(double last, double period) const;
    void add_grain(double centre, double from, double left, double right, float gain);
    void add_resized(double centre, double from, double left, double right, float gain, double size);
    const Mark& mark(int64_t i) const { return marks_[size_t(i & (MARKS - 1))]; }
    float in(int64_t i) const { return in_[size_t(i & (SIZE - 1))]; }
    static constexpr int SIZE = 8192, MARKS = 256, STEP = 64;
    std::vector<float> in_, out_;
    std::array<Mark, MARKS> marks_{};           // one per period of the voice, always at the same point in it
    int64_t now_ = 0, count_ = 0;               // samples taken in; marks placed
    double next_ = DELAY;                       // where the next period goes in the output
    float ratio_ = 1;
};

// The note to sing, as a MIDI number. key_root -1 allows every semitone. Keeps to `previous` (or -1) until the
// voice is clearly past the halfway point, so it never flutters between two notes.
float target_note(float midi, int key_root, int key_minor, float previous);
bool in_key(int note, int key_root, int key_minor);
// The note `steps` scale steps away (2 is a third above), or -1 without a key.
float harmony_note(float midi, int key_root, int key_minor, int steps);

inline float hz_to_midi(float hz) { return 69 + 12 * std::log2(hz / 440); }
inline float midi_to_hz(float m) { return 440 * std::exp2((m - 69) / 12); }

// Decides how far to move the voice right now.
class Tuner {
public:
    float next(float hz, int n, float speed_ms, float amount, int key_root, int key_minor);   // -> ratio
    float note() const { return note_; }        // the note being sung, or -1
private:
    float note_ = -1, moved_ = 0;
    int quiet_ = 0, sung_ = 0;                  // samples of silence, and of this note so far
};
