#include "app/fit.h"
#include <algorithm>

namespace { constexpr float A_BIT = 0.001f; }        // for rounding

Fit fill(int w, int h, const Needs& n, float monitor) {
    const float scale = std::clamp(std::min(float(w) / float(n.width), float(h) / float(n.height)), SMALLEST * monitor, LARGEST * monitor);
    return {scale, std::max(n.width, int(float(w) / scale + A_BIT))};
}
Fit within(int room_w, int room_h, const Needs& n, float monitor, const Fit& wish) {
    const float scale = std::clamp(wish.scale, SMALLEST * monitor, LARGEST * monitor);
    const int most = int(float(room_w) / scale + A_BIT);
    if (n.width <= most && float(n.height) * scale <= float(room_h) + A_BIT) return {scale, std::clamp(wish.width, n.width, most)};
    return {std::min(fill(room_w, room_h, n, monitor).scale, scale), n.width};
}
