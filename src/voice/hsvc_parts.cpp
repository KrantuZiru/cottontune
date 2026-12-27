#include "voice/hsvc_parts.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace {
namespace fs = std::filesystem;
constexpr uint64_t MOST = 1ull << 30;
[[noreturn]] void fail(const char* why) { throw LoadError{why}; }
void need(bool ok) { if (!ok) fail("The HSVC parts couldn't be put together. Unpack the newest voice-changer download and try again there."); }
}

uint64_t part_size(const fs::path& folder, const std::string& part) {
    std::ifstream f(folder / (part + "_recipe.txt"));
    std::string word;
    uint64_t n = 0;
    return f >> word >> n && word == "size" && n <= MOST ? n : 0;
}
bool has_part(const fs::path& folder, const std::string& part) {
    std::error_code e;
    const uint64_t want = part_size(folder, part), is = fs::file_size(folder / (part + ".bin"), e);
    return !e && (want ? is == want : is > 0);
}
HsvcParts hsvc_parts(const fs::path& folder) {
    std::error_code e;
    if (!fs::exists(folder / "hsvc_sing.txt", e)) return HsvcParts::none;
    if (has_part(folder, "hsvc_words") && has_part(folder, "hsvc_pitch")) return HsvcParts::ready;
    return part_size(folder, "hsvc_words") && part_size(folder, "hsvc_pitch") ? HsvcParts::missing : HsvcParts::none;
}

void build_hsvc_part(const fs::path& folder, const std::string& part, const fs::path& from, const std::function<bool()>& go_on) {
    const fs::path to = folder / (part + ".bin"), unfinished = folder / (part + ".bin.new");
    struct Tidy { const fs::path& p; ~Tidy() { std::error_code e; fs::remove(p, e); } } tidy{unfinished};
    const uint64_t size = part_size(folder, part);
    need(size > 0);
    const auto numbers = read_numbers(from);
    const auto get = [&](const std::string& name) -> const Tensor& { const auto i = numbers.find(name); need(i != numbers.end()); return i->second; };
    std::ofstream out(unfinished, std::ios::binary);
    std::ifstream recipe(folder / (part + "_recipe.txt"));
    std::string line;
    std::getline(recipe, line);
    uint64_t written = 0;
    const auto put = [&](uint64_t at, const void* data, uint64_t bytes) {
        need(at <= size && bytes <= size - at);
        out.seekp(std::streamoff(at));
        out.write(static_cast<const char*>(data), std::streamsize(bytes));
        if (!out) fail("The HSVC parts couldn't be saved. Is the disk full, or the folder protected?");
        written = std::max(written, at + bytes);
    };
    while (std::getline(recipe, line)) {
        if (!go_on()) return;
        std::istringstream s(line);
        std::string how, a, b;
        uint64_t at = 0, x = 0, y = 0;
        s >> how >> at;
        need(bool(s));
        if (how == "here") {
            s >> x >> y;
            need(bool(s) && y <= size);
            std::string raw(size_t(y), '\0');
            std::ifstream start(folder / (part + "_start.bin"), std::ios::binary);
            start.seekg(std::streamoff(x));
            start.read(raw.data(), std::streamsize(y));
            need(bool(start));
            put(at, raw.data(), y);
            continue;
        }
        s >> a;
        const Tensor& t = get(a);
        const std::vector<float>& v = t.data;
        const size_t first = t.shape.empty() ? 1 : size_t(t.shape[0]);
        need(first > 0 && !v.empty());
        const size_t row = v.size() / first;
        std::vector<float> made;
        if (how == "copy") made = v;
        else if (how == "flip") {
            need(t.shape.size() == 2);
            made.resize(v.size());
            for (size_t i = 0; i < first; ++i) for (size_t k = 0; k < row; ++k) made[k * first + i] = v[i * row + k];
        } else if (how == "rows") {
            s >> x >> y;
            need(bool(s) && x < y && y <= first);
            made.assign(v.begin() + long(x * row), v.begin() + long(y * row));
        } else if (how == "norm") {                    // a has one length for each place along the last side of b
            s >> b;
            const std::vector<float>& w = get(b).data;
            const size_t n = v.size();
            need(!w.empty() && w.size() % n == 0);
            std::vector<double> sum(n);
            for (size_t i = 0; i < w.size(); ++i) sum[i % n] += double(w[i]) * w[i];
            for (double& q : sum) { need(q > 0); q = 1 / std::sqrt(q); }
            for (size_t i = 0; i < w.size(); ++i) made.push_back(float(v[i % n] * double(w[i]) * sum[i % n]));
        } else if (how == "fuse") {
            s >> b;
            const std::vector<float>&scale = get(b + ".weight").data, &var = get(b + ".running_var").data;
            need(scale.size() == first && var.size() == first);
            made = v;
            for (size_t i = 0; i < first; ++i) {
                need(var[i] >= 0);
                const double by = scale[i] / std::sqrt(double(var[i]) + 1e-5);
                for (size_t k = 0; k < row; ++k) made[i * row + k] = float(v[i * row + k] * by);
            }
        } else need(false);
        put(at, made.data(), made.size() * 4);
    }
    out.close();
    need(bool(out) && written == size);
    std::error_code e;
    fs::rename(unfinished, to, e);
    if (e) fail("The HSVC parts couldn't be saved in the app's voice folder.");
}
