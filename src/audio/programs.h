// Which programs play sound, and what one of them plays (Windows' process loopback, Windows 10 2004 and later).
// Only reads: nothing about any program, device or volume changes.
#pragma once
#include "audio/backend.h"

std::vector<Program> programs_playing();
std::unique_ptr<Stream> open_program_sound(const std::string& id, std::function<void(const Stream&)> ready, InputCallback, std::string& error);
