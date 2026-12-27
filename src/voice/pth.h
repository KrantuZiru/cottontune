// Reads an RVC or HSVC voice file (.pth) without running anything in it.
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <variant>
#include <vector>

struct Tensor { std::vector<int64_t> shape; std::vector<float> data; };
struct VoiceFile {
    bool hsvc = false;                     // the newer kind; the rest are RVC voices
    int version = 1;                       // 1 or 2, of RVC
    int rate = 0;                          // of the sound it makes
    bool uses_pitch = true;
    int speakers = 1;
    std::string build;                     // how the model is put together, to compare with the ones we know
    std::map<std::string, Tensor> weights;
};
struct LoadError { std::string text; };    // plain words, shown to the user

std::variant<VoiceFile, LoadError> read_pth(const std::filesystem::path&);
std::map<std::string, Tensor> read_numbers(const std::filesystem::path&);      // a file with nothing but named numbers; may throw a LoadError
