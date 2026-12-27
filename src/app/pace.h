// When to draw and when to tick. Windows' timers are uneven, and a mouse can report 1000 times a second.
#pragma once
#include <algorithm>

class Pace {                                     // at most 60 pictures a second
public:
    static constexpr double FRAME_MS = 1000.0 / 60;
    bool ready(double now_ms) {                  // true: draw now
        if (now_ms - last_ < FRAME_MS) return false;
        last_ = now_ms;
        return true;
    }
private:
    double last_ = -1e9;
};

class Beat {                                     // 30 ticks a second, however unevenly it is asked
public:
    static constexpr double TICK_MS = 1000.0 / 30;
    int due(double now_ms) {                     // how many ticks to do now
        if (next_ < 0 || now_ms - next_ > 3 * TICK_MS) next_ = now_ms;       // the first, or after a long pause
        int n = 0;
        for (; next_ <= now_ms; next_ += TICK_MS) ++n;
        return n;
    }
private:
    double next_ = -1;
};
