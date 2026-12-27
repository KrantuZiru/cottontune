#include "dsp/pitch.h"
#include <algorithm>
#include <numbers>
#include <utility>

namespace {
constexpr double PI = std::numbers::pi;
constexpr float RATE = 48000;
constexpr double UNVOICED_STEP = 240;    // 5 ms pieces for breath and consonants

// Where a parabola through three neighbouring values has its lowest point, from -0.5 to 0.5.
double dip(double a, double b, double c) {
    const double bend = a - 2 * b + c;
    return bend > 1e-12 ? std::clamp(0.5 * (a - c) / bend, -0.5, 0.5) : 0.0;
}
}

// ---- hearing the pitch ----
// YIN: how much does the voice differ from itself one period earlier? The shortest delay with almost no
// difference is the period. Found on a 12 kHz copy, then measured exactly on the full-rate sound.

PitchDetector::PitchDetector() {
    double sum = 0;
    for (int i = 0; i < 32; ++i) {
        const double n = i - 15.5, w = 0.5 + 0.5 * std::cos(2 * PI * n / 33);
        taps_[size_t(i)] = float(std::sin(2 * PI * 4500 / RATE * n) / n * w);
        sum += taps_[size_t(i)];
    }
    for (auto& t : taps_) t = float(t / sum);
}

float PitchDetector::process(const float* x, int n) {
    for (int i = 0; i < n; ++i) {
        fast_[size_t(count_ & (FAST - 1))] = x[i];
        if (++count_ % DOWN) continue;
        float s = 0;
        for (int k = 0; k < 32; ++k) s += taps_[size_t(k)] * fast_[size_t((count_ - 1 - k) & (FAST - 1))];
        const int64_t c = count_ / DOWN;
        slow_[size_t((c - 1) & (SLOW - 1))] = s;
        if (c % HOP == 0) look();
    }
    return hz_;
}

void PitchDetector::look() {
    constexpr int N = WINDOW + LONGEST + 1;
    float b[N];                                            // newest first
    const int64_t c = count_ / DOWN;
    float energy = 0;
    for (int i = 0; i < N; ++i) {
        b[i] = slow_[size_t((c - 1 - i) & (SLOW - 1))];
        if (i < WINDOW) energy += b[i] * b[i];
    }
    const float was = hz_;
    hz_ = 0;
    if (energy < WINDOW * 1e-6f) { doubt_ = 0; return; }

    float d[LONGEST + 1];
    float total = 0;
    d[0] = 1;
    for (int lag = 1; lag <= LONGEST; ++lag) {
        float s = 0;
        for (int i = 0; i < WINDOW; ++i) { const float e = b[i] - b[i + lag]; s += e * e; }
        total += s;
        d[lag] = total > 0 ? s * float(lag) / total : 1;
    }
    int best = 0;
    for (int lag = SHORTEST; lag < LONGEST; ++lag)
        if (d[lag] < 0.12f) {
            while (lag + 1 < LONGEST && d[lag + 1] < d[lag]) ++lag;
            best = lag;
            break;
        }
    if (!best) {                                           // not clear-cut: only trust it in the middle of a note
        const int lag = int(std::min_element(d + SHORTEST, d + LONGEST) - d);
        if (d[lag] > (was > 0 ? 0.35f : 0.2f)) { doubt_ = 0; return; }
        best = lag;
    }

    // measure at full rate, over as many periods as fit
    auto differ = [&](int lag) {
        float s = 0;
        for (int i = 0; i < WINDOW * DOWN; ++i) {
            const float e = fast_[size_t((count_ - 1 - i) & (FAST - 1))] - fast_[size_t((count_ - 1 - i - lag) & (FAST - 1))];
            s += e * e;
        }
        return double(s);
    };
    auto refine = [&](double guess, int reach) {
        const int mid = int(std::lround(guess));
        int low = mid;
        double least = 1e30;
        for (int l = std::max(2, mid - reach); l <= mid + reach; ++l) if (const double v = differ(l); v < least) { least = v; low = l; }
        return low + dip(differ(low - 1), least, differ(low + 1));
    };
    double period = refine((best + dip(d[best - 1], d[best], d[best + 1])) * DOWN, 4);
    if (const int times = int(LONGEST * DOWN / period); times >= 2) {
        const int k = std::min(times, 4);
        const double long_way = refine(period * k, 2) / k;
        if (std::abs(long_way / period - 1) < 0.02) period = long_way;
    }
    const float found = float(RATE / period);
    if (found < LOWEST_HZ * 0.98f || found > HIGHEST_HZ * 1.02f) return;

    // a sudden octave jump is usually a mishearing: wait for a second opinion
    if (was > 0) {
        const float semis = std::abs(12 * std::log2(found / was));
        if (std::abs(semis - 12) < 1 && !(doubt_ > 0 && std::abs(found / doubt_ - 1) < 0.04f)) {
            doubt_ = found;
            hz_ = was;
            return;
        }
    }
    doubt_ = 0;
    hz_ = found;
}

// ---- moving the pitch ----

PitchShifter::PitchShifter() : in_(SIZE, 0.0f), out_(SIZE, 0.0f) {
    marks_[0] = {-2 * UNVOICED_STEP, false};
    marks_[1] = {-UNVOICED_STEP, false};
    marks_[2] = {0, false};
    count_ = 3;
}

void PitchShifter::process(const float* x, float* y, int n, float hz, float ratio, float size) {
    for (int i = 0; i < n; ++i) {
        if (now_ % STEP == 0) plan(hz, ratio, size);
        const size_t k = size_t(now_ & (SIZE - 1));
        in_[k] = x[i];
        y[i] = std::exchange(out_[k], 0.0f);
        ++now_;
    }
}

// The point in the coming period that looks most like the last mark's point in its period.
double PitchShifter::match(double last, double period) const {
    const int64_t from = std::llround(last);
    const int len = int(period), reach = std::max(2, int(period * 0.15));
    const int skip = std::max(1, len / 100);
    auto differ = [&](int lag, int stride) {
        float s = 0;
        for (int i = 0; i < len; i += stride) { const float e = in(from - i) - in(from + lag - i); s += e * e; }
        return double(s);
    };
    const int mid = int(std::lround(period));
    int best = mid;
    double least = 1e30;
    for (int lag = mid - reach; lag <= mid + reach; lag += skip) if (const double v = differ(lag, skip); v < least) { least = v; best = lag; }
    if (skip > 1) {
        const int around = best;
        least = 1e30;
        for (int lag = around - skip; lag <= around + skip; ++lag) if (const double v = differ(lag, 2); v < least) { least = v; best = lag; }
    }
    return last + best + dip(differ(best - 1, 1), differ(best, 1), differ(best + 1, 1));
}

// At the start of a note, begin at the strongest point of a period.
double PitchShifter::first_mark(double last, double period) const {
    const int64_t a = std::llround(last + 0.4 * period), b = std::llround(last + 1.2 * period);
    int64_t top = a;
    for (int64_t i = a; i <= b; ++i) if (std::abs(in(i)) > std::abs(in(top))) top = i;
    return double(top);
}

void PitchShifter::find_marks(float hz) {
    const double period = hz > 0 ? RATE / hz : UNVOICED_STEP;
    for (;;) {
        const Mark last = mark(count_ - 1);
        const double need = last.at + (hz > 0 ? 1.2 * period + 3 : period);
        if (need >= double(now_)) return;
        const double at = hz <= 0 ? last.at + period : last.voiced ? match(last.at, period) : first_mark(last.at, period);
        marks_[size_t(count_ & (MARKS - 1))] = {at, hz > 0};
        ++count_;
    }
}

void PitchShifter::add_grain(double centre, double from, double left, double right, float gain) {
    const int64_t a = std::max(now_, int64_t(std::ceil(centre - left))), b = int64_t(std::floor(centre + right));
    const double shift = from - centre;
    const int64_t whole = int64_t(std::floor(shift));
    const float t = float(shift - double(whole));          // the same fraction for the whole grain
    const float w0 = ((-0.5f * t + 1) * t - 0.5f) * t, w1 = (1.5f * t - 2.5f) * t * t + 1;
    const float w2 = ((-1.5f * t + 2) * t + 0.5f) * t, w3 = (0.5f * t - 0.5f) * t * t;
    for (int64_t i = a; i <= b; ++i) {
        const double d = double(i) - centre;
        const float w = float(0.5 + 0.5 * std::cos(PI * d / (d < 0 ? left : right)));
        const int64_t k = i + whole;
        out_[size_t(i & (SIZE - 1))] += gain * w * (w0 * in(k - 1) + w1 * in(k) + w2 * in(k + 1) + w3 * in(k + 2));
    }
}

// The same, but played faster or slower, which moves the vowels up or down. left and right are of the original.
void PitchShifter::add_resized(double centre, double from, double left, double right, float gain, double size) {
    const int64_t a = std::max(now_, int64_t(std::ceil(centre - left / size))), b = int64_t(std::floor(centre + right / size));
    for (int64_t i = a; i <= b; ++i) {
        const double d = (double(i) - centre) * size, at = from + d;
        const int64_t k = int64_t(std::floor(at));
        const float t = float(at - double(k)), w = float(0.5 + 0.5 * std::cos(PI * d / (d < 0 ? left : right)));
        const float w0 = ((-0.5f * t + 1) * t - 0.5f) * t, w1 = (1.5f * t - 2.5f) * t * t + 1;
        const float w2 = ((-1.5f * t + 2) * t + 0.5f) * t, w3 = (0.5f * t - 0.5f) * t * t;
        out_[size_t(i & (SIZE - 1))] += gain * w * (w0 * in(k - 1) + w1 * in(k) + w2 * in(k + 1) + w3 * in(k + 2));
    }
}

void PitchShifter::plan(float hz, float ratio, float size) {
    find_marks(hz);
    if (hz > 0) ratio_ = ratio;
    for (;;) {
        // the mark nearest to what should be heard at next_; it needs a neighbour on each side
        const double want = next_ - DELAY;
        int64_t i = count_ - 2;
        while (i - 1 > count_ - MARKS / 2 && i > 1 && std::abs(mark(i - 1).at - want) <= std::abs(mark(i).at - want)) --i;
        const Mark &before = mark(i - 1), &here = mark(i), &after = mark(i + 1);
        const double left = here.at - before.at, right = after.at - here.at;
        const bool plain = size == 1;
        if (next_ - (plain ? left : left / size) >= double(now_ + STEP)) return;
        if (here.voiced) {
            const double period = 0.5 * (left + right);
            const double step = std::clamp(hz > 0 ? double(RATE / (hz * ratio_)) : period / ratio_, 20.0, 1400.0);
            if (plain) add_grain(next_, here.at, left, right, float(std::clamp(step / period, 0.25, 4.0)));
            else add_resized(next_, here.at, left, right, float(std::clamp(step * size / period, 0.25, 4.0)), size);
            next_ += step;
        } else if (!plain) {
            add_resized(next_, here.at, left, right, 1, size);
            next_ += right / size;
        } else {
            add_grain(next_, here.at, left, right, 1);
            const double aligned = after.at + DELAY;       // slide back into step with the original
            next_ = aligned > next_ + 0.5 * right ? std::min(aligned, next_ + 1.5 * right) : next_ + right;
        }
    }
}

// ---- choosing the note ----

bool in_key(int note, int root, int minor) {
    if (root < 0) return true;
    static constexpr int MAJOR = 0b101010110101, MINOR = 0b010110101101;   // bit 0 is the key note
    return (minor ? MINOR : MAJOR) >> (((note - root) % 12 + 12) % 12) & 1;
}

float harmony_note(float midi, int root, int minor, int steps) {
    if (root < 0) return -1;
    int note = int(target_note(midi, root, minor, -1));
    for (int left = std::abs(steps); left > 0;) {
        note += steps > 0 ? 1 : -1;
        left -= in_key(note, root, minor);
    }
    return float(note);
}

float target_note(float midi, int root, int minor, float previous) {
    const int near = int(std::lround(midi));
    float best = float(near);
    float least = 1e9f;
    for (int n = near - 3; n <= near + 3; ++n)
        if (in_key(n, root, minor) && std::abs(float(n) - midi) < least) { least = std::abs(float(n) - midi); best = float(n); }
    if (previous >= 0 && best != previous && in_key(int(previous), root, minor)) {
        const float halfway = 0.5f * (best + previous);
        const float past = best > previous ? midi - halfway : halfway - midi;
        if (past < 0.2f) return previous;
    }
    return best;
}

float Tuner::next(float hz, int n, float speed_ms, float amount, int root, int minor) {
    if (hz <= 0) {
        quiet_ += n;
        if (quiet_ > RATE / 10) { note_ = -1; moved_ = 0; sung_ = 0; }
        return std::exp2(moved_ / 12);
    }
    quiet_ = 0;
    const float midi = hz_to_midi(hz);
    const bool settling = sung_ < RATE * 0.06f;            // the first readings of a note are rough: don't hold on to them
    if (settling) sung_ += n;
    note_ = target_note(midi, root, minor, settling ? -1 : note_);
    const float want = (note_ - midi) * amount;
    moved_ += (speed_ms < 1 ? 1.0f : 1 - std::exp(-float(n) * 1000 / (speed_ms * RATE))) * (want - moved_);
    return std::exp2(moved_ / 12);
}
