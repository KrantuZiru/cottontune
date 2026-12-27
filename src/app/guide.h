// The words of the first-time guide.
#pragma once
#include <string>

inline constexpr int GUIDE_STEPS = 4;
enum GuideStep { guide_mic, guide_level, guide_programs, guide_listen };
inline constexpr wchar_t HOME_PAGE[] = L"https://github.com/KrantuZiru/cottontune";
inline constexpr wchar_t CABLE_PAGE[] = L"https://vb-audio.com/Cable/";

struct GuidePage { std::string title, text; };
GuidePage guide_page(int step, bool on, bool has_cable);
