#include "songs.h"
#include <array>
#include <cmath>
#include <numbers>
#include <random>
#include <functional>

namespace {
using Wave = std::array<float, 4096>;
Wave make(const std::function<float(int)>& strength) {
    Wave a{};
    for (size_t i = 0; i < a.size(); ++i)
        for (int h = 1; h <= 8; ++h) a[i] += strength(h) * float(std::sin(2 * std::numbers::pi * h * double(i) / 4096));
    return a;
}
const Wave& instrument(unsigned i) {   // bright strings or guitar, soft piano or flute, hollow synth, nasal organ
    static const Wave all[] = {make([](int h) { return 1.0f / float(h); }), make([](int h) { return 1.0f / float(h * h); }),
                               make([](int h) { return h % 2 ? 1.0f / float(h) : 0.0f; }), make([](int h) { return h < 4 ? 0.6f : 0.2f; })};
    return all[i % 4];
}
struct Tone {                        // one note
    const Wave* wave = nullptr;
    double at = 0;
    float next(double hz) { at += hz / 48000; at -= std::floor(at); return (*wave)[size_t(at * 4096) & 4095]; }
};
}

Vec song(const SongKind& k, float seconds) {
    // Common pop chord rows, as steps of the scale
    static constexpr int MAJOR_ROWS[4][4] = {{0, 4, 5, 3}, {0, 5, 3, 4}, {5, 3, 0, 4}, {0, 3, 0, 4}};
    static constexpr int MINOR_ROWS[4][4] = {{0, 5, 2, 6}, {0, 3, 6, 0}, {0, 6, 5, 6}, {0, 5, 3, 4}};
    static constexpr int SCALES[2][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}};
    std::mt19937 rng(k.seed);
    const auto note = [&](int step) {                    // scale step -> semitones above the root
        const int o = step >= 0 ? step / 7 : -((6 - step) / 7);
        return SCALES[k.minor][step - 7 * o] + 12 * o;
    };
    const auto hz = [&](int octave_note) { return 440 * std::exp2((octave_note - 69 + k.cents / 100) / 12.0); };
    const auto& row = (k.minor ? MINOR_ROWS : MAJOR_ROWS)[k.seed % 4];
    const int n = int(seconds * SR), bar = int(SR * 2), beat = bar / 8;
    Vec v(size_t(n), 0.0f);
    std::array<Tone, 5> tones;
    for (size_t i = 0; i < 5; ++i) tones[i].wave = &instrument(i < 3 ? k.seed / 4 : i == 3 ? k.seed / 2 : k.seed);
    int tune = 0;
    float hit = 0;
    for (int i = 0; i < n; ++i) {
        const int chord = row[i / bar % 4];
        if (i % beat == 0) {                             // the tune moves by small steps, landing on the chord
            tune = i % (bar / 2) == 0 ? chord + 2 * int(rng() % 3) : tune + int(rng() % 3) - 1;
            hit = i / beat % 2 ? 0.4f : 1.0f;
        }
        const float fade = 1 - 0.6f * float(i % beat) / float(beat);
        float s = 0;
        for (int c = 0; c < 3; ++c) s += 0.12f * tones[size_t(c)].next(hz(60 + (k.root + note(chord + 2 * c)) % 12));
        s += 0.25f * tones[3].next(hz(36 + (k.root + note(chord)) % 12));
        s += 0.2f * fade * tones[4].next(hz(64 + k.root % 12 + note(tune) - (k.root > 6 ? 12 : 0)));
        hit *= 0.9995f;
        s += k.drums * hit * (float(rng() % 2000) / 1000 - 1);
        v[size_t(i)] = 0.5f * s;
    }
    return v;
}
