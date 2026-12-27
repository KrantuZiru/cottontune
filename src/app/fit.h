// How the window's contents are sized to the room there is: one column or two side by side, and how large.
#pragma once

struct Fit {
    int columns = 1;
    float scale = 1;                 // pixels per unit
    int width = 0;                   // units
    bool operator==(const Fit&) const = default;
};
struct Needs {                       // the smallest size of the contents, in units
    int width1, height1;             // in one column
    int width2, height2;             // side by side; height2 is 0 if there is nothing to put beside
};
inline constexpr float SMALLEST = 0.7f, LARGEST = 2;       // times the monitor's own scale

// Fills w x h pixels as well as it can: the arrangement that can be drawn larger wins.
Fit fill(int w, int h, const Needs&, float monitor);
// Keeps the arrangement and size asked for if there is room, then tries the other one, and only then gets smaller.
Fit within(int room_w, int room_h, const Needs&, float monitor, const Fit& wish);
