// What HSVC voices need besides the outlines in the download: two large files of numbers. They are made on this PC from two
// public files, as hsvc_words_recipe.txt and hsvc_pitch_recipe.txt in the voice folder say (tools/make_hsvc_recipe.py).
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include "voice/pth.h"

enum class HsvcParts { none, missing, ready };                 // none: not even the outlines, as in an older download
HsvcParts hsvc_parts(const std::filesystem::path& voice_folder);
uint64_t part_size(const std::filesystem::path& voice_folder, const std::string& part);        // 0 = there is no recipe
bool has_part(const std::filesystem::path& voice_folder, const std::string& part);
// Makes <part>.bin. Stops, leaving nothing, when go_on says false. Throws a LoadError
void build_hsvc_part(const std::filesystem::path& voice_folder, const std::string& part, const std::filesystem::path& from, const std::function<bool()>& go_on);
