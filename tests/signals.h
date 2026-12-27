// Test signals and measurements. Levels are "sine" levels: a full-scale sine is 0 dB.
#pragma once
#include <functional>
#include <vector>
#include "dsp/chain.h"

using Vec = std::vector<float>;
constexpr float SR = 48000.0f;

Vec sine(float hz, float seconds, float db);
Vec noise(float seconds, float db, unsigned seed = 1);
Vec voice(float hz, float seconds, float db = -12);                       // buzz with vowel resonances
Vec voice(const std::function<float(float)>& hz_at, float seconds, float db = -12);
Vec silence(float seconds);

Vec part(const Vec&, float from_s, float to_s);
Vec join(std::initializer_list<Vec>);
Vec left(const Vec& lr);
Vec right(const Vec& lr);
Vec mono(const Vec& lr);

float level_db(const Vec&);
float peak(const Vec&);
float pitch_hz(const Vec&);
float band_db(const Vec&, float lo, float hi);
float max_step(const Vec&);
float cents(float hz, float ref);
bool all_finite(const Vec&);

struct Out { Vec main, monitor; };                                        // stereo, interleaved
Out render(Chain&, const Vec& in, int block = 480);
Out render(const Params&, const Vec& in, int block = 480);
