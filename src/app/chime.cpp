#include "app/chime.h"
#include <algorithm>
#include <cmath>
#include <numbers>

std::vector<uint8_t> chime(float first_hz, float then_hz) {
    constexpr int RATE = 48000, NOTE = RATE * 9 / 100, FADE = RATE / 100;
    std::vector<uint8_t> w;
    const auto put = [&](uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) w.push_back(uint8_t(v >> 8 * i)); };
    const auto word = [&](const char* s) { w.insert(w.end(), s, s + 4); };
    const uint32_t data = 2 * NOTE * 2;
    word("RIFF"); put(36 + data, 4); word("WAVE");
    word("fmt "); put(16, 4); put(1, 2); put(1, 2); put(RATE, 4); put(RATE * 2, 4); put(2, 2); put(16, 2);
    word("data"); put(data, 4);
    for (float hz : {first_hz, then_hz}) for (int i = 0; i < NOTE; ++i) {
        const float fade = std::min({1.0f, float(i) / FADE, float(NOTE - 1 - i) / FADE});
        put(uint32_t(int32_t(std::lround(0.1f * 32767 * fade * std::sin(2 * std::numbers::pi_v<float> * hz * float(i) / RATE)))) & 0xffff, 2);
    }
    return w;
}
