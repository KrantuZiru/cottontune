#include "app/fit.h"
#include <algorithm>

namespace {
constexpr float A_BIT = 0.001f;            // for rounding
int least_width(const Needs& n, int columns) { return columns == 2 ? n.width2 : n.width1; }
}

Fit fill(int w, int h, const Needs& n, float monitor) {
    const float one = std::min(float(w) / float(n.width1), float(h) / float(n.height1));
    const float two = n.height2 > 0 ? std::min(float(w) / float(n.width2), float(h) / float(n.height2)) : 0;
    const float scale = std::clamp(std::max(one, two), SMALLEST * monitor, LARGEST * monitor);
    const int columns = two > one && float(n.width2) * scale <= float(w) + 1 ? 2 : 1;     // rather scroll down than cut off the side
    return {columns, scale, std::max(least_width(n, columns), int(float(w) / scale + A_BIT))};
}

Fit within(int room_w, int room_h, const Needs& n, float monitor, const Fit& wish) {
    const float scale = std::clamp(wish.scale, SMALLEST * monitor, LARGEST * monitor);
    for (int columns : {wish.columns, 3 - wish.columns}) {
        const int least = least_width(n, columns), height = columns == 2 ? n.height2 : n.height1, most = int(float(room_w) / scale + A_BIT);
        if (height > 0 && least <= most && float(height) * scale <= float(room_h) + A_BIT)
            return {columns, scale, columns == wish.columns ? std::clamp(wish.width, least, most) : least};
    }
    Fit f = fill(room_w, room_h, n, monitor);
    f.scale = std::min(f.scale, scale);
    f.width = least_width(n, f.columns);
    return f;
}
