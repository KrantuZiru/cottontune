// The live pitch: the note with its needle, and the last 8 seconds as a graph. Looks like Vocal Coach's Live pitch.
#pragma once
#include "app/ui_kit.h"
#include "dsp/steady.h"

std::string note_name(int midi);                 // 60 -> "C4"
std::string how_close(float cents);              // "In tune", "12\u00A2 sharp (too high)"

struct NoteBox : Control {
    std::string title;
    SungNote note;
    std::string idle;                            // said before the first note
    void paint(Canvas&, bool) override;
};

struct PitchGraph : Control {
    static constexpr int POINTS = 800;           // 8 s
    static constexpr float SPAN = 16;            // notes from bottom to top, at least
    std::vector<float> trail;                    // newest last; 0 = none
    std::vector<float> tuned;                    // the same after tuning, drawn as a thin light line
    float low = 50, span = SPAN;                 // the note at the bottom, and how many are shown
    bool moving = false, resizing = false;
    void follow();                               // moves towards what is sung and heard, a little at a time
    bool empty() const;                          // nothing to see
    void paint(Canvas&, bool) override;
};
