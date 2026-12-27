// How much sound an output device keeps waiting, so that a busy PC doesn't leave it with nothing to play.
#pragma once
#include <algorithm>

// The step to ask an output for, out of what it offers (all in frames). Windows gives a stream room for only about
// two steps, so the smallest ones would leave no room for the cushion.
inline int pick_period(int least, int unit, int most, int rate) {
    const int want = (rate * 15 / 1000 + 1) / 2;
    unit = std::max(unit, 1);
    return std::clamp((want + unit - 1) / unit * unit, least, most);
}

class Cushion {
public:
    Cushion() = default;
    Cushion(int period, int rate, int room) : period_(period), most_(std::min(room, rate * 40 / 1000)) {
        const int least = rate * 15 / 1000;          // two steps of a fast device would only be about 5 ms
        hold_ = std::min(most_, period * std::max(2, (least + period - 1) / period));
    }
    int hold() const { return hold_; }               // frames kept waiting right after each refill
    // `waiting` frames are left. Returns how many to add now.
    int refill(int waiting) {
        if (waiting <= 0) {
            ++ran_out_;
            hold_ = std::min(most_, hold_ + period_);
        }
        return std::max(0, hold_ - waiting);
    }
    int ran_out() const { return ran_out_; }         // times nothing was left
private:
    int period_ = 480, most_ = 960, hold_ = 960, ran_out_ = 0;
};
