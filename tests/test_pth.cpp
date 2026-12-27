#include "check.h"
#include "temp.h"
#include "voice/pth.h"
#include <array>
#include <cstring>
#include <fstream>

namespace {
namespace fs = std::filesystem;
const fs::path DATA = "tests/data";
using Read = std::variant<VoiceFile, LoadError>;
std::string error(const Read& r) { return r.index() ? std::get<1>(r).text : ""; }
bool says(const Read& r, const char* word) { return error(r).find(word) != std::string::npos; }
std::string bytes(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
void write(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }

std::string le(uint64_t v, int n) { std::string s; for (int i = 0; i < n; ++i) s += char(v >> (8 * i)); return s; }
uint32_t crc(const std::string& s) {
    uint32_t c = ~0u;
    for (unsigned char b : s) { c ^= b; for (int i = 0; i < 8; ++i) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); }
    return ~c;
}
// A plain zip like PyTorch's, so that tests can put anything in it
std::string zip(const std::vector<std::pair<std::string, std::string>>& files) {
    std::string all, index;
    for (auto& [name, body] : files) {
        const std::string mid = le(20, 2) + le(0, 2) + le(0, 2) + le(0, 4) + le(crc(body), 4) + le(body.size(), 4) + le(body.size(), 4) + le(name.size(), 2) + le(0, 2);
        index += "PK\1\2" + le(20, 2) + mid + le(0, 2) + le(0, 2) + le(0, 2) + le(0, 4) + le(all.size(), 4) + name;
        all += "PK\3\4" + mid + name + body;
    }
    return all + index + "PK\5\6" + le(0, 4) + le(files.size(), 2) + le(files.size(), 2) + le(index.size(), 4) + le(all.size(), 4) + le(0, 2);
}
std::string text(const std::string& s) { return "X" + le(s.size(), 4) + s; }
std::string number(int64_t v) { return "\x8a\x08" + le(uint64_t(v), 8); }
// A voice with one tensor that says it has this size, step and place in a storage of `stored` numbers
std::string voice_with(int64_t size, int64_t step, int64_t offset, int64_t stored, size_t real) {
    std::string p = "\x80\x02}(" + text("config") + "](";
    for (int v : {1025, 32, 192, 192, 768, 2, 6, 3, 0}) p += number(v);
    p += text("1") + "](" + number(3) + "e](](" + number(1) + "ee](" + number(10) + "e" + number(512) + "](" + number(16) + "e" + number(1) + number(256) + number(40000) + "e";
    p += text("weight") + "}" + text("a") + "ctorch._utils\n_rebuild_tensor_v2\n((" + text("storage") + "ctorch\nFloatStorage\n" + text("0") + text("cpu") + number(stored) + "tQ";
    p += number(offset) + number(size) + "\x85" + number(step) + "\x85\x89" "ccollections\nOrderedDict\n)RtRsu.";
    return zip({{"v/data.pkl", p}, {"v/data/0", std::string(real * 4, '\1')}});
}
}

TEST(reads_small_v2_file) {
    const Read r = read_pth(DATA / "v2.pth");
    CHECK(error(r) == "");
    if (r.index()) return;
    const VoiceFile& v = std::get<0>(r);
    CHECK(v.version == 2 && v.rate == 40000 && v.uses_pitch && v.speakers == 3);
    CHECK(v.weights.size() == 4);
    const Tensor& a = v.weights.at("a.weight");
    CHECK((a.shape == std::vector<int64_t>{2, 3}));
    CHECK((a.data == std::vector<float>{-0.5f, -0.25f, 0, 0.25f, 0.5f, 0.75f}));
    CHECK((v.weights.at("b.bias").data == std::vector<float>{1.5f, -2, 65504, 5.9604645e-08f}));
    CHECK((v.weights.at("c.turned").shape == std::vector<int64_t>{3, 2}));
    CHECK((v.weights.at("c.turned").data == std::vector<float>{0, 3, 1, 4, 2, 5}));
}

TEST(reads_small_v1_file) {
    const Read r = read_pth(DATA / "v1.pth");
    CHECK(error(r) == "");
    if (r.index()) return;
    const VoiceFile& v = std::get<0>(r);
    CHECK(v.version == 1 && v.rate == 32000 && !v.uses_pitch && v.speakers == 3);
    CHECK((v.weights.at("a.weight").data == std::vector<float>{-0.5f, -0.25f, 0, 0.25f, 0.5f, 0.75f}));
}

TEST(reads_small_hsvc_file) {
    const Read r = read_pth(DATA / "hsvc.pth");
    CHECK(error(r) == "");
    if (r.index()) return;
    const VoiceFile& v = std::get<0>(r);
    CHECK(v.hsvc && v.rate == 48000 && v.uses_pitch && v.speakers == 3);
    CHECK(v.build == "hop_in=480 nyquist_ratio=0.99 sample_rate=48000 silence_thresh_db=-64 use_soft_limiter=1 use_spec_res=0");
    CHECK((v.weights.at("a.weight").data == std::vector<float>{-0.5f, -0.25f, 0, 0.25f, 0.5f, 0.75f}));
    CHECK(!std::get<0>(read_pth(DATA / "v2.pth")).hsvc);
    CHECK(says(read_pth(DATA / "hsvc_rate.pth"), "32000"));
    CHECK(says(read_pth(DATA / "hsvc_embedder.pth"), "contentvec"));
}

TEST(hostile_file_runs_nothing) {
    for (const char* name : {"hostile.pth", "hostile4.pth"}) {
        CHECK(fs::exists(DATA / name));
        CHECK(says(read_pth(DATA / name), "system"));      // names what it asked for
    }
    CHECK(!fs::exists("hostile_ran.txt"));
}

TEST(damaged_files_are_refused) {
    Temp t;
    const std::string good = bytes(DATA / "v2.pth");
    CHECK(good.size() > 1000);
    int refused = 0, tried = 0;
    for (size_t n = 0; n < good.size(); n += 97, ++tried) { write(t.dir / "cut.pth", good.substr(0, n)); refused += read_pth(t.dir / "cut.pth").index() == 1; }
    CHECK(refused == tried);
    for (size_t at = 0; at < good.size(); at += 13) {       // any one byte changed: never a crash
        std::string s = good; s[at] = char(s[at] ^ 0xff);
        write(t.dir / "flip.pth", s);
        read_pth(t.dir / "flip.pth");
    }
    std::string s = good;                                   // a changed weight is noticed
    const size_t half = s.find(std::string("\x00\xb8\x00\xb4", 4));
    CHECK(half != std::string::npos);
    if (half != std::string::npos) { s[half + 1] ^= 4; write(t.dir / "weight.pth", s); CHECK(says(read_pth(t.dir / "weight.pth"), "damaged")); }
    write(t.dir / "text.pth", "This is only a renamed text file.");
    CHECK(says(read_pth(t.dir / "text.pth"), "isn't a voice"));
    CHECK(error(read_pth(t.dir / "missing.pth")) != "");
    CHECK(error(read_pth(t.dir)) != "");
}

TEST(sizes_that_lie_are_refused) {
    Temp t;
    const auto r = [&](int64_t size, int64_t step, int64_t offset, int64_t stored, size_t real) {
        write(t.dir / "a.pth", voice_with(size, step, offset, stored, real));
        return read_pth(t.dir / "a.pth");
    };
    CHECK(error(r(8, 1, 0, 8, 8)) == "");                   // the honest one is fine
    CHECK(error(r(4, 2, 1, 8, 8)) == "");
    CHECK(says(r(9, 1, 0, 8, 8), "damaged"));
    CHECK(says(r(8, 1, 1, 8, 8), "damaged"));
    CHECK(says(r(8, 1, 0, 9, 8), "damaged"));
    CHECK(says(r(-8, 1, 0, 8, 8), "damaged"));
    CHECK(says(r(8, 1, -1, 8, 8), "damaged"));
    CHECK(says(r(2, INT64_MAX, 0, 8, 8), "damaged"));
    CHECK(says(r(INT64_MAX, 0, 0, 8, 8), "damaged"));       // one number, repeated for ever
    CHECK(says(r(INT64_MAX / 2, 1, 0, INT64_MAX / 2, 8), "damaged"));
}

TEST(old_format_is_refused_kindly) { CHECK(says(read_pth(DATA / "old.pth"), "old format")); CHECK(says(read_pth(DATA / "old.pth"), "Applio")); }

TEST(unsupported_parts_are_named) {
    CHECK(says(read_pth(DATA / "vocoder.pth"), "RefineGAN"));
    CHECK(says(read_pth(DATA / "embedder.pth"), "japanese-hubert-base"));
    CHECK(says(read_pth(DATA / "training.pth"), "training"));
}
