// The note being sung, how close it is and how steadily it is held. Judged as Vocal Coach does (stability.py).
#pragma once
#include <vector>

struct SungNote {
    bool singing = false;
    float midi = -1;                 // calmed, so a needle can follow it; stays at the last note after singing. -1 = none yet
    float held = 0, best = 0;        // seconds on this note; the longest steady one
    enum Kind { waiting, rock_steady, steady, shaky, wobbly, vibrato } kind = waiting;
    float wobble = 0;                // cents
};

class NoteWatch {
public:
    static constexpr float STEP = 0.01f;       // seconds between pitches
    explicit NoteWatch(float new_note = 1.25f) : new_note_(new_note) {}      // how far away another note begins, in piano keys
    void push(float hz);                       // 0 = not singing
    const SungNote& now() const { return now_; }
private:
    struct Point { int at; float midi; };
    void calm(float midi);
    void hold(float midi);
    void judge();
    void forget();
    float new_note_;
    SungNote now_;
    bool calming_ = false;
    int step_ = 0, far_ = 0, quiet_ = 0, began_ = 0;
    std::vector<Point> note_, next_;           // this note's pitches; what may be the start of the next one
};
