#pragma once
#include <atomic>
#include <filesystem>
#include <string>
// A folder of its own for one test, removed afterwards.
struct Temp {
    std::filesystem::path dir;
    Temp() {
        static std::atomic<int> n{0};
        dir = std::filesystem::temp_directory_path() / ("krantu-voice-test-" + std::to_string(++n) + "-" + std::to_string(std::hash<const void*>{}(this)));
        std::filesystem::create_directories(dir);
    }
    ~Temp() { std::error_code e; std::filesystem::remove_all(dir, e); }
};
