// The short sound that says what a shortcut did, for when the window can't be seen.
#pragma once
#include <cstdint>
#include <vector>

std::vector<uint8_t> chime(float first_hz, float then_hz);       // a whole .wav file in memory
