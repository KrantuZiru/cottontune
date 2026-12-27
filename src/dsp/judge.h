// A second look at the pitch, for a voice that is changed a moment later. The detector loses a note while it dies
// away, so the same sound is also listened to backwards, where that end is a beginning.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include "dsp/pitch.h"

// A voice that starts or breaks roughly seems to jump an octave for a moment. Nobody sings that fast, so such a moment
// joins the longer notes beside it. A jump at the very end stays: it may be a new note. Steps before `known` stay as they are.
inline void steady_octaves(float* hz, int known, int steps) {
    constexpr int SHORT = 10;                              // 100 ms: a rough 60 ms is misheard for up to 90
    const auto octaves = [](float a, float b) { return std::log2(a / b); };
    const auto jump = [&](int i) { return hz[i - 1] <= 0 || hz[i] <= 0 || std::abs(octaves(hz[i], hz[i - 1])) > 0.7f; };
    for (int length = 1; length < SHORT; ++length)         // the shortest first
        for (int a = 0, b; a < steps; a = b) {
            for (b = a + 1; b < steps && !jump(b);) ++b;
            if (hz[a] <= 0 || b - a != length || a < known || b == steps) continue;
            int before = 0, after = 0;                     // how long the notes on both sides are
            for (int i = a; i > 0 && hz[i - 1] > 0 && (i == a || !jump(i)); --i) ++before;
            for (int i = b; i < steps && hz[i] > 0 && (i == b || !jump(i)); ++i) ++after;
            if (std::max(before, after) <= length) continue;
            const float off = after >= before ? octaves(hz[b], hz[b - 1]) : octaves(hz[a - 1], hz[a]);
            const float whole = std::round(off);
            if (std::abs(off - whole) < 0.2f) for (int i = a; i < b; ++i) hz[i] *= std::exp2(whole);
        }
}

// x holds `steps` steps of 10 ms; heard[i] is what a PitchDetector said at the end of step i, about 20 ms after it
// was sung. out[i] is the pitch during step i, or 0; its first `known` steps were judged before and stay as they are.
inline void judge(const float* x, int steps, const float* heard, int known, float* out) {
    constexpr int STEP = 480, LATE = 2;                    // the detector is as late backwards as it is forwards
    std::vector<float> back(static_cast<size_t>(steps)), turned(STEP);
    PitchDetector d;
    for (int i = steps - 1; i >= 0; --i) {
        std::reverse_copy(x + i * STEP, x + (i + 1) * STEP, turned.begin());
        back[size_t(i)] = d.process(turned.data(), STEP);
    }
    const auto apart = [](float a, float b) { return std::abs(std::log2(a / b)); };
    float before = known > 0 ? out[known - 1] : 0;
    for (int i = known; i < steps; ++i) {
        const float f = heard[std::min(i + LATE, steps - 1)];                              // the newest is used until the next is known
        const float b = i >= LATE && i + 2 * LATE < steps ? back[size_t(i - LATE)] : 0;    // it needs a moment to begin, too
        float hz = f > 0 && b > 0 ? std::sqrt(f * b) : std::max(f, b);
        if (f > 0 && b > 0 && apart(f, b) > 0.25f) hz = before > 0 && apart(f, before) < apart(b, before) ? f : b;
        out[i] = before = hz;
    }
    steady_octaves(out, known, steps);
}
