// The Krantu app family look, and the older dark-blue one. Colours match Vocal Coach's theme.py.
#pragma once
#include <cstdint>

struct Theme {
    uint32_t window, field, text, dim, button, button_hot, light, shadow, edge, accent, select, accent2, strip_a, strip_b, panel;
    bool bevel;
    uint32_t danger = 0xc0392b;
};

inline constexpr Theme KRANTU{0x3f3f3f, 0x262626, 0xf2f2f2, 0xb9b9b9, 0x4d4d4d, 0x5e5e5e, 0x7a7a7a, 0x242424, 0x151515,
                              0xff9a1a, 0xc85a00, 0xffb04a, 0x9a3600, 0xffa31a, 0x363636, true};
inline constexpr Theme OLD_LOOK{0x12141a, 0x1f232c, 0xe5e7eb, 0x9aa3b5, 0x262a35, 0x2f3442, 0x323745, 0x323745, 0x0d0f14,
                                0x2563eb, 0x2563eb, 0x60a5fa, 0x1b1e27, 0x1b1e27, 0x1b1e27, false};
