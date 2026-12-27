// A Fourier transform of a fixed size, with real and imaginary parts apart so that it runs quickly.
#pragma once
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

class Fourier {
public:
    explicit Fourier(int n) : n_(size_t(n)), cos_(size_t(n)), sin_(size_t(n)), swap_(size_t(n)) {
        for (size_t len = 2; len <= n_; len <<= 1)         // the turns of each round, one round after another
            for (size_t k = 0; k < len / 2; ++k) {
                const double a = -2 * std::numbers::pi * double(k) / double(len);
                cos_[len / 2 + k] = float(std::cos(a));
                sin_[len / 2 + k] = float(std::sin(a));
            }
        for (size_t i = 1, j = 0; i < n_; ++i) {
            size_t bit = n_ >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            swap_[i] = j ^= bit;
        }
    }
    // The other direction is run(im, re), which gives the sound times n
    void run(float* re, float* im) const {
        for (size_t i = 0; i < n_; ++i) if (i < swap_[i]) { std::swap(re[i], re[swap_[i]]); std::swap(im[i], im[swap_[i]]); }
        for (size_t half = 1; half < n_; half <<= 1) {
            const float *c = &cos_[half], *s = &sin_[half];
            for (size_t i = 0; i < n_; i += 2 * half) {
                float *__restrict ar = re + i, *__restrict ai = im + i, *__restrict br = ar + half, *__restrict bi = ai + half;
                for (size_t k = 0; k < half; ++k) {
                    const float r = br[k] * c[k] - bi[k] * s[k], m = br[k] * s[k] + bi[k] * c[k];
                    br[k] = ar[k] - r; bi[k] = ai[k] - m;
                    ar[k] += r; ai[k] += m;
                }
            }
        }
    }
private:
    size_t n_;
    std::vector<float> cos_, sin_;
    std::vector<size_t> swap_;
};
