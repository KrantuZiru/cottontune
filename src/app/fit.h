// How the window's contents are sized to the room there is.
#pragma once

struct Fit {
    float scale = 1;                 // pixels per unit
    int width = 0;                   // units
    bool operator==(const Fit&) const = default;
};
struct Needs { int width, height; };                       // the smallest size of the contents, in units
inline constexpr float SMALLEST = 0.7f, LARGEST = 2;       // times the monitor's own scale

Fit fill(int w, int h, const Needs&, float monitor);       // fills w x h pixels as well as it can
// Keeps the size asked for if there is room, and gets smaller if not.
Fit within(int room_w, int room_h, const Needs&, float monitor, const Fit& wish);
