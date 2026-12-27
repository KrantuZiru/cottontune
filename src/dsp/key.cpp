#include "dsp/key.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace {
constexpr double PI = std::numbers::pi;
constexpr double SLOW_RATE = 12000;
constexpr float LOWEST = 60, HIGHEST = 1600;       // where chords and bass are; higher up it is mostly overtones

// How often each note is heard in music of a major and a minor key, starting from the key note. Major is from
// Albrecht & Shanahan (2013). Theirs for minor is classical music, which mostly raises the seventh note; pop
// doesn't, so minor is adjusted for that. Tested on made-up songs only (tests/songs.cpp).
constexpr double MAJOR[12] = {.238, .006, .111, .006, .137, .094, .016, .214, .009, .080, .008, .081};
constexpr double MINOR[12] = {.210, .006, .100, .140, .015, .110, .010, .170, .085, .015, .120, .019};

void fft(std::vector<std::complex<float>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const auto step = std::polar(1.0, -2 * PI / double(len));
        std::vector<std::complex<float>> turn(len / 2);
        std::complex<double> t = 1;
        for (auto& x : turn) { x = std::complex<float>(t); t *= step; }
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * turn[k];
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
    }
}

double alike(const std::array<double, 12>& heard, const double* key, int root) {      // correlation, -1..1
    double mh = 0, mk = 0;
    for (int i = 0; i < 12; ++i) { mh += heard[size_t(i)] / 12; mk += key[i] / 12; }
    double hk = 0, hh = 0, kk = 0;
    for (int i = 0; i < 12; ++i) {
        const double h = heard[size_t((i + root) % 12)] - mh, k = key[i] - mk;
        hk += h * k; hh += h * h; kk += k * k;
    }
    return hh > 0 ? hk / std::sqrt(hh * kk) : 0;
}
}

KeyFinder::KeyFinder() : slow_(FRAME, 0.0f) {
    double sum = 0;
    for (int i = 0; i < 32; ++i) {                 // keeps what is above 4.5 kHz from folding down
        const double n = i - 15.5, w = 0.5 + 0.5 * std::cos(2 * PI * n / 33);
        taps_[size_t(i)] = float(std::sin(2 * PI * 4500 / 48000 * n) / n * w);
        sum += taps_[size_t(i)];
    }
    for (auto& t : taps_) t = float(t / sum);
}

void KeyFinder::push(const float* x, int n) {
    for (int i = 0; i < n; ++i) {
        recent_[size_t(count_ & 31)] = std::isfinite(x[i]) ? x[i] : 0.0f;
        if (++count_ % DOWN) continue;
        float s = 0;
        for (int k = 0; k < 32; ++k) s += taps_[size_t(k)] * recent_[size_t((count_ - 1 - k) & 31)];
        slow_[size_t(slow_count_ & (FRAME - 1))] = s;
        if (++slow_count_ % HOP == 0) look();
    }
}

void KeyFinder::look() {
    float energy = 0;                              // of the newest part only
    for (int i = 1; i <= HOP; ++i) { const float s = slow_[size_t((slow_count_ - i) & (FRAME - 1))]; energy += s * s; }
    if (energy < HOP * 1e-6f) return;
    heard_ += float(HOP / SLOW_RATE);

    std::vector<std::complex<float>> a(FRAME);
    for (int i = 0; i < FRAME; ++i)
        a[size_t(i)] = slow_[size_t((slow_count_ + i) & (FRAME - 1))] * float(0.5 - 0.5 * std::cos(2 * PI * i / FRAME));
    fft(a);
    const int from = int(LOWEST * FRAME / SLOW_RATE), to = int(HIGHEST * FRAME / SLOW_RATE);
    std::vector<float> m(size_t(to + 14));
    for (size_t i = 0; i < m.size(); ++i) m[i] = std::abs(a[i]);
    const float top = *std::max_element(m.begin() + from, m.begin() + to);

    // Only clear peaks count: a note stands out from its surroundings, a drum doesn't.
    std::array<double, FINE> now{};
    double sum = 0;
    for (int k = from; k < to; ++k) {
        const float p = m[size_t(k)], l = m[size_t(k - 1)], r = m[size_t(k + 1)];
        if (p < l || p <= r || p < 0.02f * top) continue;
        float around = 0;
        for (int j = 3; j <= 12; ++j) around += m[size_t(k - j)] + m[size_t(k + j)];
        if (p < 3 * around / 20) continue;
        const double ll = std::log(l + 1e-9), lp = std::log(p + 1e-9), lr = std::log(r + 1e-9), bend = ll - 2 * lp + lr;
        const double hz = (k + (bend < 0 ? std::clamp(0.5 * (ll - lr) / bend, -0.5, 0.5) : 0)) * SLOW_RATE / FRAME;
        const double midi = 69 + 12 * std::log2(hz / 440);
        // Overtones of a note below aren't notes: they would add a major third to every minor chord. So take away
        // about what an overtone would have, and keep the rest.
        float extra = 0;
        for (int h : {3, 5, 6, 7}) if (const int low = int(std::lround(double(k) / h)); low >= from / 2)
            extra = std::max(extra, 0.8f / float(h) * std::max({m[size_t(low - 1)], m[size_t(low)], m[size_t(low + 1)]}));
        const double w = std::pow(std::max(0.0f, p * p - extra * extra), 0.4);                  // so the bass doesn't drown out the chords
        now[size_t((int(std::lround(midi * 10)) % FINE + FINE) % FINE)] += w;
        sum += w;
    }
    if (sum > 0) for (int i = 0; i < FINE; ++i) notes_[size_t(i)] += now[size_t(i)] / sum;     // loud parts count no more than quiet ones
}

KeyGuess KeyFinder::guess() const {
    std::complex<double> lean = 0;                 // which way the song is tuned
    for (int i = 0; i < FINE; ++i) lean += std::polar(notes_[size_t(i)], 2 * PI * i / 10);
    if (std::abs(lean) == 0) return {};
    const double off = std::arg(lean) / (2 * PI);  // semitones, -0.5..0.5
    std::array<double, 12> heard{};
    double sum = 0;
    for (int i = 0; i < FINE; ++i) {
        const double at = i / 10.0 - off;
        const int note = int(std::lround(at));
        const double w = notes_[size_t(i)] * std::pow(std::cos(PI * (at - note)), 2);          // between two notes counts little
        heard[size_t((note % 12 + 12) % 12)] += w;
        sum += w;
    }

    // Two things tell a key: how the notes are shared out, and how much of the song stays inside its seven notes.
    const auto notes_of = [](int root, int minor) { return minor ? (root + 3) % 12 : root; };
    const auto inside = [&](int root, int minor) {
        double in = 0;
        for (int step : {0, 2, 4, 5, 7, 9, 11}) in += heard[size_t((notes_of(root, minor) + step) % 12)] / sum;
        return in;
    };
    const auto fit = [&](int root, int minor) { return alike(heard, minor ? MINOR : MAJOR, root) + 2 * inside(root, minor); };
    KeyGuess g;
    double best = -9, rival = -9;
    for (int minor = 0; minor < 2; ++minor) for (int root = 0; root < 12; ++root)
        if (const double f = fit(root, minor); f > best) { best = f; g.root = root; g.minor = minor; }
    for (int minor = 0; minor < 2; ++minor) for (int root = 0; root < 12; ++root)
        if (notes_of(root, minor) != notes_of(g.root, g.minor)) rival = std::max(rival, fit(root, minor));
    // Even noise fits one key best, but it spreads over all twelve notes.
    g.sure = float(std::clamp((best - rival) / 0.2, 0.0, 1.0) * std::clamp((inside(g.root, g.minor) - 0.65) / 0.15, 0.0, 1.0));
    if (g.sure < 0.05f) return {};
    return g;
}
