#include "signals.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <random>

static float amp(float db) { return std::pow(10.0f, db / 20); }

Vec silence(float s) { return Vec(size_t(s * SR), 0.0f); }

Vec sine(float hz, float s, float db) {
    Vec v(size_t(s * SR));
    for (size_t i = 0; i < v.size(); ++i) v[i] = amp(db) * float(std::sin(2 * std::numbers::pi * hz * double(i) / SR));
    return v;
}

Vec noise(float s, float db, unsigned seed) {
    std::mt19937 rng(seed);
    std::normal_distribution<float> d(0, amp(db) / std::sqrt(2.0f));
    Vec v(size_t(s * SR));
    for (auto& x : v) x = d(rng);
    return v;
}

Vec voice(const std::function<float(float)>& hz_at, float s, float db) {
    auto res = [](float f, float c, float bw, float g) { const float d = (f - c) / bw; return g / (1 + d * d); };
    Vec v(size_t(s * SR));
    double ph = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        const float f0 = hz_at(float(i) / SR);
        ph += f0 / SR;
        ph -= std::floor(ph);
        double sum = 0;
        for (int k = 1; k * f0 < 9000 && k < 120; ++k) {
            const float f = k * f0;
            const float a = (0.05f + res(f, 700, 90, 1) + res(f, 1200, 110, 0.6f) + res(f, 2600, 160, 0.35f)) / std::sqrt(float(k));
            sum += a * std::sin(2 * std::numbers::pi * k * ph + 0.4 * k);
        }
        v[i] = float(sum);
    }
    const float g = amp(db) / amp(level_db(v));
    for (auto& x : v) x *= g;
    return v;
}
Vec voice(float hz, float s, float db) { return voice([hz](float) { return hz; }, s, db); }

Vec part(const Vec& v, float a, float b) {
    const size_t i = std::min(v.size(), size_t(a * SR)), j = std::min(v.size(), size_t(b * SR));
    return Vec(v.begin() + i, v.begin() + std::max(i, j));
}
Vec join(std::initializer_list<Vec> parts) {
    Vec r;
    for (auto& p : parts) r.insert(r.end(), p.begin(), p.end());
    return r;
}
static Vec pick(const Vec& lr, float l, float r) {
    Vec v(lr.size() / 2);
    for (size_t i = 0; i < v.size(); ++i) v[i] = l * lr[2 * i] + r * lr[2 * i + 1];
    return v;
}
Vec left(const Vec& lr) { return pick(lr, 1, 0); }
Vec right(const Vec& lr) { return pick(lr, 0, 1); }
Vec mono(const Vec& lr) { return pick(lr, 0.5f, 0.5f); }

float level_db(const Vec& v) {
    double e = 0;
    for (float x : v) e += double(x) * x;
    return float(10 * std::log10(2 * e / std::max<size_t>(1, v.size()) + 1e-20));
}
float peak(const Vec& v) { float p = 0; for (float x : v) p = std::max(p, std::abs(x)); return p; }
float cents(float hz, float ref) { return 1200 * std::log2(hz / ref); }
bool all_finite(const Vec& v) { return std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x); }); }
float max_step(const Vec& v) {
    float m = 0;
    for (size_t i = 1; i < v.size(); ++i) m = std::max(m, std::abs(v[i] - v[i - 1]));
    return m;
}

// Autocorrelation: rough period first, then refined over many periods.
float pitch_hz(const Vec& v) {
    const int n = int(std::min<size_t>(v.size(), 24000));
    const float* x = v.data() + (v.size() - n) / 2;
    auto corr = [&](int lag) {
        double c = 0, a = 1e-12, b = 1e-12;
        for (int i = 0; i + lag < n; ++i) { c += double(x[i]) * x[i + lag]; a += double(x[i]) * x[i]; b += double(x[i + lag]) * x[i + lag]; }
        return c / std::sqrt(a * b);
    };
    const int lo = 24, hi = std::min(n / 2, 1000);
    std::vector<double> c(hi + 1, 0.0);
    double best = 0;
    for (int l = lo; l <= hi; ++l) { c[l] = corr(l); if (l > lo + 1) best = std::max(best, c[l]); }
    int lag = 0;
    for (int l = lo + 1; l < hi; ++l) if (c[l] > 0.9 * best && c[l] >= c[l - 1] && c[l] >= c[l + 1]) { lag = l; break; }
    if (!lag) return 0;
    auto top = [&](int l) {   // sub-sample position of the peak near l
        for (int k = 0; k < 8; ++k) {
            const double a = corr(l - 1), b = corr(l), d = corr(l + 1);
            if (a > b) --l; else if (d > b) ++l; else return l + (a - d) / (2 * (a - 2 * b + d) - 1e-15);
        }
        return double(l);
    };
    double period = top(lag);
    for (int m : {2, 4, 8, 16}) {
        const double l = period * m;
        if (l > n / 3) break;
        period = top(int(std::lround(l))) / m;
    }
    return float(SR / period);
}

float band_db(const Vec& v, float lo, float hi) {
    size_t n = 1;
    while (n * 2 <= v.size() && n < 65536) n *= 2;
    const size_t off = (v.size() - n) / 2;
    std::vector<std::complex<double>> a(n);
    double wsum = 0;
    for (size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * double(i) / double(n));
        wsum += w * w;
        a[i] = v[off + i] * w;
    }
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> wl = std::polar(1.0, -2 * std::numbers::pi / double(len));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w = 1;
            for (size_t k = 0; k < len / 2; ++k, w *= wl) {
                const auto u = a[i + k], t = a[i + k + len / 2] * w;
                a[i + k] = u + t;
                a[i + k + len / 2] = u - t;
            }
        }
    }
    double e = 0;
    for (size_t k = 1; k < n / 2; ++k) {
        const double f = double(k) * SR / double(n);
        if (f >= lo && f <= hi) e += std::norm(a[k]);
    }
    return float(10 * std::log10(4 * e / (double(n) * wsum) + 1e-20));
}

Out render(Chain& c, const Vec& in, int block) {
    Out o{Vec(in.size() * 2), Vec(in.size() * 2)};
    for (size_t i = 0; i < in.size(); i += block) {
        const int n = int(std::min<size_t>(block, in.size() - i));
        c.process(&in[i], n, &o.main[2 * i], &o.monitor[2 * i]);
    }
    return o;
}
Out render(const Params& p, const Vec& in, int block) { Chain c(p); return render(c, in, block); }
