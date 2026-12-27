#include "voice/hsvc_sing.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include "dsp/fourier.h"

namespace {
using Floats = std::vector<float>;
constexpr float PI = std::numbers::pi_v<float>;
constexpr int HOP = 480, HALF = 240, WINDOW = 960, SIZE = 2048, BINS = SIZE / 2 + 1, PAD = (SIZE - WINDOW) / 2, KEPT = WINDOW - HALF;
constexpr int LATE = 4;                    // frames of 5 ms: how long the raw sound waits for the network
constexpr float TOP_HZ = 0.99f * 24000, TAPER_HZ = 800;

// Quick ones the compiler can run side by side. Right to about seven digits
inline float wrapped(float x) {            // to -pi..pi
    const float t = x * (1 / (2 * PI)), n = float(int(t + (t < 0 ? -0.5f : 0.5f)));
    return (x - n * 6.28125f) - n * 1.9353071795864769e-3f;
}
inline float quick_sin(float x) {
    x = wrapped(x);
    x = x > PI / 2 ? PI - x : x < -PI / 2 ? -PI - x : x;
    const float y = x * x;
    return x * (1 + y * (-1.6666666e-1f + y * (8.3333294e-3f + y * (-1.9840699e-4f + y * (2.7525562e-6f + y * -2.3889859e-8f)))));
}
inline float quick_cos(float x) { return quick_sin(wrapped(x) + PI / 2); }
inline float quick_exp(float x) {
    const float t = std::clamp(x, -80.0f, 80.0f) * 1.44269504f, n = float(int(t + (t < 0 ? -0.5f : 0.5f))), f = (t - n) * 0.693147181f;
    const float e = 1 + f * (1 + f * (0.5f + f * (1.6666667e-1f + f * (4.1666668e-2f + f * (8.3333338e-3f + f * 1.3888889e-3f)))));
    return e * std::bit_cast<float>((int(n) + 127) << 23);
}
inline float limit01(float x) { return std::min(std::max(x, 0.0f), 1.0f); }

// Keeps the last `wait` numbers back
struct Delay {
    size_t wait;
    Floats kept;
    explicit Delay(int n) : wait(size_t(n)) { clear(); }
    void clear() { kept.assign(wait, 0); }
    Floats next(const Floats& x) {
        Floats y = kept;
        y.insert(y.end(), x.begin(), x.end());
        kept.assign(y.end() - long(wait), y.end());
        y.resize(x.size());
        return y;
    }
};

struct Spectrum { std::array<float, BINS> re{}, im{}; };

struct Bands {                             // the network's 256 bands, evenly spaced to the ear, and the bins between them
    std::array<int, BINS> below{};
    std::array<float, BINS> up{};
    std::array<float, 256> hz{}, high{};   // high: 0 up to 1.6 kHz, 1 from 3 kHz
    std::array<float, SIZE> causal{};
    std::array<float, WINDOW> window{};
    Bands() {
        const double step = 200.0 / 3, bend = std::log(6.4) / 27, top = 15 + std::log(24.0) / bend;
        for (size_t b = 0; b < 256; ++b) {
            const double m = top * double(b) / 255;
            hz[b] = float(m < 15 ? m * step : 1000 * std::exp(bend * (m - 15)));
            high[b] = limit01((hz[b] - 1600) / 1400);
        }
        std::array<double, 256> centre{};
        std::copy(hz.begin(), hz.end(), centre.begin());
        centre[255] = 24000;
        for (size_t k = 0, b = 0; k < BINS; ++k) {
            const double f = 24000.0 * double(k) / (BINS - 1);
            while (b < 254 && centre[b + 1] < f) ++b;
            below[k] = int(b);
            up[k] = float((f - centre[b]) / (centre[b + 1] - centre[b]));
        }
        for (size_t q = 0; q < WINDOW / 2; ++q) causal[q] = float((q ? 2 : 1) * 0.5 * (1 + std::cos(std::numbers::pi * double(q) / (WINDOW / 2))) / SIZE);
        for (size_t i = 0; i < WINDOW; ++i) window[i] = float(0.5 - 0.5 * std::cos(2 * std::numbers::pi * double(i) / WINDOW));
    }
    template <class Out> void spread(const float* band, Out& bin) const {
        for (size_t k = 0; k < BINS; ++k) { const float a = band[below[k]]; bin[k] = a + up[k] * (band[below[k] + 1] - a); }
    }
};

const Fourier& fourier() { static const Fourier f(SIZE); return f; }
const Bands& bands() { static const Bands b; return b; }

// Two sounds at once, as the real and the imaginary part of one
void analyse(const float* a, const float* b, Spectrum& x, Spectrum& y) {
    alignas(16) float re[SIZE] = {}, im[SIZE] = {};
    const auto& w = bands().window;
    for (int i = 0; i < WINDOW; ++i) { re[PAD + i] = a[i] * w[size_t(i)]; im[PAD + i] = b[i] * w[size_t(i)]; }
    fourier().run(re, im);
    for (int k = 0; k < BINS; ++k) {
        const int m = (SIZE - k) % SIZE;
        x.re[size_t(k)] = 0.5f * (re[k] + re[m]); x.im[size_t(k)] = 0.5f * (im[k] - im[m]);
        y.re[size_t(k)] = 0.5f * (im[k] + im[m]); y.im[size_t(k)] = 0.5f * (re[m] - re[k]);
    }
}
void sound_of(const Spectrum& x, const Spectrum& y, float* a, float* b) {       // windowed again, ready to be laid over each other
    alignas(16) float re[SIZE], im[SIZE];
    for (int k = 0; k < BINS; ++k) {
        const size_t i = size_t(k);
        const bool end = k == 0 || k == BINS - 1;
        const float xi = end ? 0 : x.im[i], yi = end ? 0 : y.im[i];
        re[k] = x.re[i] - yi; im[k] = xi + y.re[i];
        if (!end) { re[SIZE - k] = x.re[i] + yi; im[SIZE - k] = y.re[i] - xi; }
    }
    fourier().run(im, re);
    const auto& w = bands().window;
    for (int i = 0; i < WINDOW; ++i) { a[i] = re[PAD + i] * w[size_t(i)] / SIZE; b[i] = im[PAD + i] * w[size_t(i)] / SIZE; }
}
// The delays that go with a filter's strength, for one that rings only after a sound: for two filters at once
void natural_phase(const std::array<float, BINS>& a, const std::array<float, BINS>& b, float* pa, float* pb) {
    alignas(16) float re[SIZE], im[SIZE];
    for (int k = 0; k < BINS; ++k) { re[k] = a[size_t(k)]; im[k] = b[size_t(k)]; if (k && k < BINS - 1) { re[SIZE - k] = re[k]; im[SIZE - k] = im[k]; } }
    fourier().run(im, re);
    const auto& c = bands().causal;
    for (int i = 0; i < SIZE; ++i) { re[i] *= c[size_t(i)]; im[i] *= c[size_t(i)]; }
    fourier().run(re, im);
    for (int k = 0; k < BINS; ++k) { const int m = (SIZE - k) % SIZE; pa[k] = 0.5f * (im[k] - im[m]); pb[k] = -0.5f * (re[k] - re[m]); }
}

// Every overtone up to 23.8 kHz at once, by a formula for their sum. With several classes each starts elsewhere, which
// makes the buzz softer at the same loudness
void buzz(const std::vector<double>& turns, const Floats& hz, const float* phases, int classes, Floats& out) {
    const size_t n = hz.size();
    out.assign(n, 0);
    const float C = float(classes), start = TOP_HZ - TAPER_HZ;
    const auto sum = [](float x, float phase, float first, float last) {
        const float count = std::max(last - first + 1, 0.0f), w = wrapped(x), half = quick_sin(0.5f * w);
        const bool small = std::abs(half) < 1e-6f;
        const float many = quick_sin(0.5f * count * w) / (small ? 1.0f : half);
        return (small ? count : many) * quick_cos(0.5f * (first + last) * w + phase);
    };
    for (int c = 0; c < classes; ++c) {
        const float k = float(c), first = c == 0, phase = phases[c];
        const double kd = c, Cd = classes;
        for (size_t i = 0; i < n; ++i) {
            const double a = Cd * turns[i], b = kd * turns[i];
            const float x = float(2 * std::numbers::pi * (a - double(int(a)))), base = float(2 * std::numbers::pi * (b - double(int(b)))) + phase;
            const float f = hz[i], flat = std::floor((start / f - k) / C), top = std::ceil((TOP_HZ / f - k) / C) - 1;
            const float slope = PI * C * f / TAPER_HZ, offset = PI * (k * f - start) / TAPER_HZ, from = std::max(flat + 1, first);
            out[i] += sum(x, base, first, flat) + 0.5f * sum(x, base, from, top) + 0.25f * (sum(x + slope, base + offset, from, top) + sum(x - slope, base - offset, from, top));
        }
    }
    for (size_t i = 0; i < n; ++i) out[i] *= 0.25f / std::sqrt(0.5f * std::max(TOP_HZ / hz[i] - 0.5f, 1.0f));
}

Floats steady_pitch(const Floats& hz) {    // a pitch for every step, also between notes, so that it never sweeps
    Floats r(hz.size());
    const auto sung = [&](size_t i) { return i < hz.size() && hz[i] > 1; };
    const auto at = [&](size_t i) { return std::clamp(hz[i], 35.0f, 2400.0f); };
    for (size_t i = 0; i < hz.size(); ++i) {
        const bool before = i > 0 && sung(i - 1), after = sung(i + 1);
        r[i] = sung(i) ? at(i) : before && after ? 0.5f * (at(i - 1) + at(i + 1)) : after ? at(i + 1) : before ? at(i - 1) : 150;
    }
    return r;
}
Floats every_sample(const Floats& v) {     // v holds two steps from before; gives the sound's own time, one step late
    Floats r((v.size() - 2) * HOP);
    for (size_t i = 0; i < r.size(); ++i) {
        const float at = 0.5f + (float(i % HOP) + 0.5f) / HOP;
        const size_t k = i / HOP + (at >= 1);
        const float f = at >= 1 ? at - 1 : at;
        r[i] = v[k] * (1 - f) + v[k + 1] * f;
    }
    return r;
}
float between(const Floats& v, int frame) {                // steps of 10 ms seen from frames of 5
    const float at = std::clamp((float(frame) + 0.5f) / 2 - 0.5f, 0.0f, float(v.size() - 1));
    const size_t i = size_t(at), j = std::min(i + 1, v.size() - 1);
    return v[i] + (at - float(i)) * (v[j] - v[i]);
}
}

struct HsvcSinger::Impl {
    int frames = 0;
    bool first = true;
    double turn = 0;
    float last_pitch = 0, last_loud = 0, last_open = 0, last_sure = 0;
    Floats old_hz = Floats(2), old_sure = Floats(2), old_open = Floats(2);
    std::array<Floats, 5> wave;                            // two buzzes and three noises, with KEPT samples from before
    std::array<Floats, 2> late_wave;                       // the buzzes once more, for the frames in between
    Delay late_a{LATE * HALF + HALF / 2}, late_b{LATE * HALF + HALF / 2}, half_later{HALF / 2}, open_sound{DELAY - HOP};
    Delay open{6}, sure{6}, pitch{7};
    std::vector<std::array<Spectrum, 5>> raw;              // the last LATE frames, then the new ones
    std::vector<Floats> described;                         // the last two frames
    std::vector<std::array<float, 512>> strengths;         // of the buzzes' filters in the last 6 frames
    std::array<std::array<float, BINS>, 2> last_size{}, last_phase{};
    Floats laid = Floats(WINDOW), laid_between = Floats(WINDOW);
    Floats now_open, now_sure, now_hz, open_now;           // for finish()

    Impl() { clear_waves(); }
    void clear_waves() {
        for (Floats& w : wave) w.assign(KEPT, 0);
        for (Floats& w : late_wave) w.assign(KEPT, 0);
        raw.assign(LATE, {});
        described.assign(2, Floats(SOURCES * BANDS));
    }

    static Floats twice(const Floats& x, float& last, bool first) {
        Floats y;
        float a = first ? x[0] : last;
        for (const float b : x) { y.push_back(0.75f * a + 0.25f * b); y.push_back(0.25f * a + 0.75f * b); a = b; }
        last = a;
        return y;
    }
    static Floats joined(Floats& old, const Floats& now) {
        Floats v = old;
        v.insert(v.end(), now.begin(), now.end());
        old.assign(v.end() - 2, v.end());
        return v;
    }
    static void append(Floats& w, const Floats& x) { w.erase(w.begin(), w.end() - KEPT); w.insert(w.end(), x.begin(), x.end()); }

    Input begin(const Floats& hz, const Floats& sureness, const std::vector<Loud>& loud, const Floats& noise) {
        const size_t steps = hz.size(), n = steps * HOP;
        frames = int(2 * steps);
        Input in{Floats(steps * PROSODY), Floats(size_t(SOURCES * BANDS * frames))};
        Floats gate(steps);
        for (size_t i = 0; i < steps; ++i) {
            const float sung = hz[i] > 1, height = 0.5f * (std::log2(std::max(hz[i], 30.0f)) - std::log2(200.0f)) * sung;
            const float e = std::clamp((loud[i].all + 80) / 80, 0.0f, 1.0f);
            gate[i] = 1 / (1 + std::exp(-(loud[i].all + 64) / 3));
            float* p = &in.prosody[i * PROSODY];
            const bool start = first && i == 0;
            p[0] = height; p[1] = start ? 0 : (height - last_pitch) * sung; p[2] = sung; p[3] = std::clamp(sureness[i], 0.0f, 1.0f);
            for (int k = 0; k < 6; ++k) { const float a = std::ldexp(PI, k) * height; p[4 + 2 * k] = std::sin(a) * sung; p[5 + 2 * k] = std::cos(a) * sung; }
            p[16] = e; p[17] = start ? 0 : e - last_loud;
            p[18] = (1 - sung) * std::clamp((loud[i].high - loud[i].all + 30) / 30, 0.0f, 1.0f) * gate[i];
            last_pitch = height;
            last_loud = e;
        }

        // The raw sound
        const Floats h2 = joined(old_hz, hz), s2 = joined(old_sure, sureness), g2 = joined(old_open, gate);
        Floats breath(h2.size());
        for (size_t i = 0; i < h2.size(); ++i) breath[i] = h2[i] > 1 ? (0.35f + 0.65f * std::clamp(s2[i], 0.0f, 1.0f)) * g2[i] : 0;
        const Floats f = every_sample(steady_pitch(h2)), v = every_sample(breath);
        now_open = every_sample(g2);
        std::vector<double> turns(n);
        for (size_t i = 0; i < n; ++i) { turn += double(f[i]) / 48000; turn -= std::floor(turn); turns[i] = turn; }
        constexpr float together = 0, scattered[7] = {0.0f, 2.39996f, 4.79993f, 0.91671f, 3.31667f, 5.71664f, 1.83342f};
        std::array<Floats, 5> now;
        buzz(turns, f, &together, 1, now[0]);
        buzz(turns, f, scattered, 7, now[1]);
        for (int k = 2; k < 5; ++k) now[size_t(k)].resize(n);
        for (size_t i = 0; i < n; ++i) {
            now[0][i] *= v[i]; now[1][i] *= v[i];
            const float white = noise[i] * 0.25f * now_open[i], a = float(2 * std::numbers::pi * turns[i]);
            now[2][i] = white; now[3][i] = white * quick_cos(a) * v[i]; now[4][i] = white * quick_sin(a) * v[i];
        }
        for (size_t k = 0; k < 5; ++k) append(wave[k], now[k]);
        append(late_wave[0], late_a.next(now[0]));
        append(late_wave[1], late_b.next(now[1]));

        // What it consists of, every 5 ms
        raw.erase(raw.begin(), raw.end() - LATE);
        described.erase(described.begin(), described.end() - 2);
        for (int t = 0; t < frames; ++t) {
            std::array<Spectrum, 5>& s = raw.emplace_back();
            Spectrum none;
            analyse(&wave[0][size_t(t * HALF)], &wave[1][size_t(t * HALF)], s[0], s[1]);
            analyse(&wave[3][size_t(t * HALF)], &wave[4][size_t(t * HALF)], s[3], s[4]);
            analyse(&wave[2][size_t(t * HALF)], &wave[2][size_t(t * HALF)], s[2], none);
            Floats& d = described.emplace_back(SOURCES * BANDS);
            for (size_t c = 0; c < SOURCES; ++c) {
                const auto size = [&](size_t k) { return std::log(std::max(std::hypot(s[c].re[k], s[c].im[k]), 1e-5f)); };
                for (size_t b = 0; b < BANDS; ++b) {
                    const float at = (float(b) + 0.5f) * BINS / BANDS - 0.5f;
                    const size_t k = size_t(at);
                    d[c * BANDS + b] = size(k) + (at - float(k)) * (size(k + 1) - size(k));
                }
            }
        }
        for (int t = 0; t < frames; ++t) for (size_t b = 0; b < size_t(SOURCES * BANDS); ++b) in.source[b * size_t(frames) + size_t(t)] = described[size_t(t)][b];

        open_now = open.next(twice(gate, last_open, first));
        now_sure = sure.next(twice(sureness, last_sure, first));
        now_hz.clear();
        for (const float x : hz) now_hz.insert(now_hz.end(), 2, x);
        now_hz = pitch.next(now_hz);
        return in;
    }

    Floats finish(const float* filters) {
        const Bands& B = bands();
        const size_t F = size_t(frames);
        const auto band = [&](int part, size_t t, float* to) { const float* p = filters + size_t(part * 256) * F + t; for (size_t b = 0; b < 256; ++b) to[b] = p[b * F]; };
        Floats hz(F / 2), sureness(F / 2), weak(F / 2), edge(F / 2);
        for (size_t i = 0; i < F / 2; ++i) { hz[i] = now_hz[2 * i]; sureness[i] = now_sure[2 * i]; }
        for (size_t i = 0; i < F / 2; ++i) weak[i] = hz[i] > 1 && ((i > 0 && hz[i - 1] <= 1) || (i + 1 < F / 2 && hz[i + 1] <= 1)) && sureness[i] < 0.2f;
        for (size_t i = 0; i < F / 2; ++i) for (size_t j = i < 2 ? 0 : i - 2; j < std::min(i + 3, F / 2); ++j) edge[i] = std::max(edge[i], weak[j]);

        // Breath first, because how much of it stays depends on the frames next to it
        std::vector<Spectrum> breath(F);
        std::vector<std::array<float, BINS>> buzz_gain(F);
        Floats middle(F), upper(F);
        for (size_t t = 0; t < F; ++t) {
            Spectrum& y = breath[t];
            for (int c = 0; c < 3; ++c) {
                std::array<float, 256> g, r, i;
                std::array<float, BINS> G, R, I;
                band(4 + 3 * c, t, g.data()); band(5 + 3 * c, t, r.data()); band(6 + 3 * c, t, i.data());
                for (float& x : g) x = std::clamp(x, -12.0f, 4.5f);
                B.spread(g.data(), G); B.spread(r.data(), R); B.spread(i.data(), I);
                const Spectrum& x = raw[t][size_t(2 + c)];
                for (size_t k = 0; k < BINS; ++k) {
                    const float m = quick_exp(G[k]) / std::sqrt(R[k] * R[k] + I[k] * I[k] + 1e-6f), a = m * R[k], b = m * I[k];
                    y.re[k] += x.re[k] * a - x.im[k] * b;
                    y.im[k] += x.re[k] * b + x.im[k] * a;
                }
            }
            const float note = between(hz, int(t)), sung = limit01(between(sureness, int(t))), onset = between(edge, int(t)), one = 1 / std::max(note, 1.0f);
            const float high = limit01((note - 250) / 80), mid = limit01((note - 90) / 50), mix = limit01((note - 200) / 140) * limit01(sung / 0.65f), not_sung = limit01(1 - sung / 0.45f);
            float m = 0, u = 0;
            for (size_t k = 0; k < BINS; ++k) {
                const float f = float(k) * 24000 / (BINS - 1);
                buzz_gain[t][k] = 1 - 0.95f * onset * limit01((f - 5000) / 4000);
                const float below = std::max(limit01((0.95f - f * one) / 0.23f) * high * sung, 0.85f * limit01((0.80f - f * one) / 0.18f) * mid * sung);
                const float g = limit01((f - 55) / 45) * limit01((0.99f - f / 24000) / 0.065f) * (1 - 0.9f * mix * limit01((4400 - f) / 2600)) * (1 - below) * (1 - 0.8f * not_sung * limit01((340 - f) / 180));
                y.re[k] *= g; y.im[k] *= g;
                const float p = y.re[k] * y.re[k] + y.im[k] * y.im[k], w = limit01((f - 12000) / 1800);
                u += p * w;
                m += p * limit01((f - 4500) / 1000) * (1 - w);
            }
            middle[t] = m; upper[t] = u;
        }

        Floats y(F * HALF + KEPT), z = y;
        std::copy_n(laid.begin(), KEPT, y.begin());
        std::copy_n(laid_between.begin(), KEPT, z.begin());
        for (size_t t = 0; t < F; ++t) {
            const size_t a = t ? t - 1 : 0, b = std::min(t + 1, F - 1);
            const float around_up = (upper[a] + upper[t] + upper[b]) / 3, around_mid = 0.9f * (middle[a] + middle[t] + middle[b]) / 3;
            const float excess = std::max(10 * std::log10((around_up + 1e-8f) / (around_mid + 1e-8f)) - 0.75f, 0.0f), knee = std::min(excess, 2.0f);
            const float less = (1 - std::max(std::pow(10.0f, -(knee * knee / 4 + excess - knee) / 20), std::sqrt(0.1f))) * limit01(1 - between(sureness, int(t)) / 0.65f);
            Spectrum whole = breath[t], mixed;
            for (size_t k = 0; k < BINS; ++k) {
                const float g = 1 - less * limit01((float(k) * 24000 / (BINS - 1) - 12000) / 1800);
                whole.re[k] *= g; whole.im[k] *= g;
            }

            // The buzzes' filters. Sudden single peaks high up would click, so they are held near what was usual lately
            std::array<float, 512> s;
            band(0, t, s.data()); band(1, t, s.data() + 256);
            for (float& x : s) x = std::clamp(x, -12.0f, 4.5f);
            if (strengths.empty()) strengths.assign(6, s);
            strengths.push_back(s);
            const float unsung = now_hz[t] > 1 ? 0 : std::log(0.15f);
            for (size_t i = 0; i < 512; ++i) {
                const float w = B.high[i % 256];
                if (w <= 0) continue;
                std::array<float, 7> last;
                for (size_t j = 0; j < 7; ++j) last[j] = strengths[strengths.size() - 7 + j][i];
                std::nth_element(last.begin(), last.begin() + 3, last.end());
                const float over = std::max(s[i] - (last[3] + 0.85f), 0.0f);
                s[i] += w * (0.3f * std::tanh(over / 0.3f) - over + unsung);
            }
            strengths.erase(strengths.begin());
            std::array<std::array<float, BINS>, 2> size, phase, turned;
            for (size_t c = 0; c < 2; ++c) {
                std::array<float, 256> d;
                band(2 + int(c), t, d.data());
                for (float& x : d) x = std::tanh(x) * PI;
                B.spread(s.data() + 256 * c, size[c]);
                B.spread(d.data(), turned[c]);
            }
            natural_phase(size[0], size[1], phase[0].data(), phase[1].data());
            Spectrum in[2];
            analyse(&late_wave[0][t * HALF], &late_wave[1][t * HALF], in[0], in[1]);
            for (size_t c = 0; c < 2; ++c) {
                auto &S = size[c], &P = phase[c];
                const Spectrum &x = raw[t][c], &q = in[c];
                const float open = open_now[t];
                if (first && t == 0) for (size_t k = 0; k < BINS; ++k) { last_size[c][k] = quick_exp(S[k]) * buzz_gain[t][k] * open; last_phase[c][k] = P[k] + turned[c][k]; }
                for (size_t k = 0; k < BINS; ++k) {
                    const float p = P[k] + turned[c][k], g = quick_exp(S[k]) * buzz_gain[t][k];
                    const float re = 0.5f * g * quick_cos(p), im = 0.5f * g * quick_sin(p);
                    whole.re[k] += x.re[k] * re - x.im[k] * im;
                    whole.im[k] += x.re[k] * im + x.im[k] * re;
                    // and halfway between this frame and the last, which makes fast changes smooth
                    const float now = g * open, m = 0.5f * (last_size[c][k] + now), w = last_phase[c][k] + 0.5f * wrapped(p - last_phase[c][k]);
                    const float r2 = m * quick_cos(w), i2 = m * quick_sin(w);
                    mixed.re[k] += q.re[k] * r2 - q.im[k] * i2;
                    mixed.im[k] += q.re[k] * i2 + q.im[k] * r2;
                    last_size[c][k] = now;
                    last_phase[c][k] = p;
                }
            }
            for (size_t k = 0; k < BINS; ++k) { whole.re[k] *= open_now[t]; whole.im[k] *= open_now[t]; }
            float one[WINDOW], two[WINDOW];
            sound_of(whole, mixed, one, two);
            for (size_t i = 0; i < WINDOW; ++i) { y[t * HALF + i] += one[i]; z[t * HALF + i] += two[i]; }
        }
        std::copy(y.end() - KEPT, y.end(), laid.begin());
        std::copy(z.end() - KEPT, z.end(), laid_between.begin());
        y.resize(F * HALF);
        const Floats main = half_later.next(y), gate = open_sound.next(now_open);
        for (size_t i = 0; i < y.size(); ++i) {
            const float x = (main[i] + 0.5f * z[i]) / 1.5f, a = std::abs(x);      // windows laid over each other add up to 1.5
            const float held = a <= 0.85f ? x : std::copysign(0.85f + 0.145f * std::tanh((a - 0.85f) / 0.145f), x);
            y[i] = std::clamp(held * gate[i], -1.0f, 1.0f);
        }
        first = false;
        return y;
    }
};

HsvcSinger::HsvcSinger() : d_(std::make_unique<Impl>()) {}
HsvcSinger::~HsvcSinger() = default;
void HsvcSinger::restart() { d_ = std::make_unique<Impl>(); }
HsvcSinger::Input HsvcSinger::begin(const Floats& hz, const Floats& sure, const std::vector<Loud>& loud, const Floats& noise) { return d_->begin(hz, sure, loud, noise); }
Floats HsvcSinger::finish(const float* filters) { return d_->finish(filters); }
