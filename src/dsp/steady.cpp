#include "dsp/steady.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include "dsp/pitch.h"

namespace {
constexpr float CALM_S = 0.137f;               // Vocal Coach's needle smoothing at its usual setting
constexpr int ATTACK = 15, WINDOW = 120;       // steps: the slide into a note is left out, then the last 1.2 s count

float middle(std::vector<float> v) {
    const size_t h = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + long(h), v.end());
    if (v.size() % 2) return v[h];
    return (v[h] + *std::max_element(v.begin(), v.begin() + long(h))) / 2;
}
}

void NoteWatch::push(float hz) {
    ++step_;
    if (hz > 0) {
        quiet_ = 0;
        const float midi = hz_to_midi(hz);
        now_.singing = true;
        calm(midi);
        hold(midi);
    } else {
        ++quiet_;
        if (quiet_ > 10) forget();
        if (quiet_ > 12) { calming_ = false; far_ = 0; }
        if (quiet_ > 35) now_.singing = false;
    }
    if (step_ % 10 == 0) judge();
}

void NoteWatch::calm(float midi) {             // averages small wobbles; a real change of note goes straight through
    if (!calming_) { now_.midi = midi; calming_ = true; far_ = 0; }
    else if (std::abs(midi - now_.midi) > 1) { if (++far_ >= 4) { now_.midi = midi; far_ = 0; } }
    else {
        far_ = 0;
        now_.midi += (1 - std::exp(-STEP / CALM_S)) * (midi - now_.midi);
    }
}

void NoteWatch::forget() {
    note_.clear();
    next_.clear();
    now_.held = 0;
}

void NoteWatch::hold(float midi) {
    if (note_.empty()) began_ = step_;
    else {
        std::vector<float> last;
        for (size_t i = note_.size() - std::min<size_t>(note_.size(), 20); i < note_.size(); ++i) last.push_back(note_[i].midi);
        if (std::abs(midi - middle(std::move(last))) > new_note_) {
            next_.push_back({step_, midi});
            if (next_.size() >= 8) { note_ = std::move(next_); next_.clear(); began_ = note_.front().at; }
            now_.held = float(note_.back().at - began_) * STEP;
            return;
        }
        note_.insert(note_.end(), next_.begin(), next_.end());
        next_.clear();
    }
    note_.push_back({step_, midi});
    if (note_.size() > 600) note_.erase(note_.begin(), note_.begin() + 200);
    now_.held = float(step_ - began_) * STEP;
}

void NoteWatch::judge() {
    if (note_.empty()) return;
    const int last = note_.back().at;
    std::vector<Point> p;
    for (auto& x : note_) if (x.at >= began_ + ATTACK && x.at >= last - WINDOW) p.push_back(x);
    if (p.size() < 25) { now_.kind = SungNote::waiting; return; }

    const double n = double(p.size());         // take the slow drift out; what is left is wobble or vibrato
    double mt = 0, mm = 0, tt = 0, tm = 0;
    for (auto& x : p) { mt += x.at / n; mm += x.midi / n; }
    for (auto& x : p) { tt += (x.at - mt) * (x.at - mt); tm += (x.at - mt) * (x.midi - mm); }
    std::vector<double> left;
    double power = 0;
    for (auto& x : p) { left.push_back(100 * (x.midi - mm - tm / tt * (x.at - mt))); power += left.back() * left.back() / n; }
    now_.wobble = float(std::sqrt(power));

    double band = 0, all = 0;                  // vibrato is a regular wave, 3.5 to 8.5 times a second
    if (p.size() >= 50) for (int k = 6; k <= 76; ++k) {
        double re = 0, im = 0;
        for (size_t i = 0; i < left.size(); ++i) {
            const double w = left[i] * (0.5 - 0.5 * std::cos(2 * std::numbers::pi * double(i) / (n - 1))), a = 2 * std::numbers::pi * k * double(i) / 512;
            re += w * std::cos(a); im += w * std::sin(a);
        }
        const double e = re * re + im * im;
        all += e;
        if (k >= 18 && k <= 43) band += e;
    }
    const bool vibrato = now_.wobble > 10 && band > 0.55 * all && all > 0;
    now_.kind = vibrato ? SungNote::vibrato : now_.wobble < 8 ? SungNote::rock_steady : now_.wobble < 16 ? SungNote::steady
              : now_.wobble < 28 ? SungNote::shaky : SungNote::wobbly;
    if (vibrato || now_.wobble < 20) now_.best = std::max(now_.best, now_.held);
}
