// The real window around a View.
#pragma once
#include "app/view.h"

inline constexpr wchar_t WINDOW_CLASS[] = L"CottontoneWindow";
inline bool play_chimes = true;                       // off when nothing may touch a real device
int run_window(AppModel&, const std::filesystem::path& log = {}, bool minimised = false);                                                    // returns when it is closed
bool save_picture(View&, float scale, const std::filesystem::path& bmp);
