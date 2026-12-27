// The arithmetic of HSVC voices, against PyTorch's own answers in build/hsvc-ref/ (made by make_ref.py of the HSVC trial)
#include "check.h"
#include "signals.h"
#include "voice/hsvc_hear.h"
#include "voice/hsvc_sing.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>

namespace {
Vec ref(const char* name) {
    std::ifstream f(std::filesystem::path("build/hsvc-ref") / name, std::ios::binary | std::ios::ate);
    if (!f) throw SkipTest{"no build/hsvc-ref"};
    Vec v(size_t(f.tellg()) / 4);
    f.seekg(0);
    f.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * 4));
    return v;
}
double furthest(const Vec& a, const Vec& b, size_t from = 0, size_t to = size_t(-1)) {
    CHECK(a.size() == b.size());
    double m = 0;
    for (size_t i = from; i < std::min({a.size(), b.size(), to}); ++i) m = std::max(m, std::abs(double(a[i]) - b[i]));
    return m;
}
double off(const Vec& a, const Vec& b) {                                // as a share of b
    CHECK(a.size() == b.size());
    double e = 0, s = 1e-20;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) { e += std::pow(a[i] - b[i], 2); s += std::pow(b[i], 2); }
    return std::sqrt(e / s);
}
std::vector<Loud> louds(const Vec& e, const Vec& h) { std::vector<Loud> v; for (size_t i = 0; i < e.size(); ++i) v.push_back({e[i], h[i]}); return v; }
Vec cut(const Vec& v, size_t at, size_t n) { return Vec(v.begin() + long(at), v.begin() + long(at + n)); }
constexpr size_t T = 16;
const Vec FLAT(size_t(HsvcSinger::FILTERS * HsvcSinger::FILTER_BANDS) * 2 * T, 0.0f);
Vec sing(HsvcSinger& s, float hz, float db, unsigned seed = 1) {        // a chunk with filters that let everything through
    std::mt19937 r{seed};
    std::normal_distribution<float> normal;
    Vec noise(T * 480);
    for (float& x : noise) x = normal(r);
    Vec filters = FLAT;
    for (size_t k : {4u, 7u, 10u}) std::fill_n(filters.begin() + long(k * 256 * 2 * T), 256 * 2 * T, -6.0f);
    s.begin(Vec(T, hz), Vec(T, hz > 0 ? 0.9f : 0.0f), std::vector<Loud>(T, {db, db - 20}), noise);
    return s.finish(filters.data());
}
}

TEST(hsvc_loudness_matches_the_original) {
    const Vec x = ref("clip48"), e = ref("energy"), h = ref("high");
    Vec a, b;
    for (int i = 0; i < int(e.size()); ++i) { const Loud l = loudness(x, i); a.push_back(l.all); b.push_back(l.high); }
    CHECK_OP(furthest(a, e, 2, e.size() - 2), <, 0.01);                 // at the ends of a clip the original mirrors the sound
    CHECK_OP(furthest(b, h, 2, h.size() - 2), <, 0.01);
}
TEST(hsvc_pitch_matches_the_original) {
    const Vec s = ref("salience"), hz = ref("heard_hz");
    CHECK_OP(furthest(pitch_from(s.data(), int(hz.size())).hz, hz), <, 0.01);
}
TEST(hsvc_cleaning_matches_the_original) {
    const Vec s = ref("salience");
    Heard h = pitch_from(s.data(), int(s.size() / 360));
    clean(h, louds(ref("energy8"), ref("high8")));
    CHECK_OP(furthest(h.hz, ref("clean_hz")), <, 0.01);
    CHECK_OP(furthest(h.sure, ref("clean_sure")), <, 1e-4);
}
TEST(hsvc_cleaning_drops_blips_and_fills_gaps) {
    Heard h{Vec(40, 200.0f), Vec(40, 0.9f)};
    std::vector<Loud> e(40, {-20, -40});
    h.hz[10] = h.hz[11] = h.sure[10] = h.sure[11] = 0;                  // a gap
    for (size_t i = 20; i < 40; ++i) h.hz[i] = h.sure[i] = 0;
    h.hz[30] = 300; h.sure[30] = 0.9f;                                  // a blip
    for (size_t i = 0; i < 5; ++i) e[i].all = -70;                      // a pitch in what is hardly audible
    clean(h, e);
    CHECK_NEAR(h.hz[10], 200, 0.1); CHECK_NEAR(h.hz[11], 200, 0.1);
    CHECK(h.hz[30] == 0 && h.hz[2] == 0 && h.hz[15] == 200);
}
TEST(hsvc_loudness_is_followed_slowly) {
    LoudnessFollower f;
    const Vec sung(16, 200.0f), quiet(16, 0.0f);
    const auto at = [](float db) { return std::vector<Loud>(16, {db, db - 20}); };
    CHECK(f.next(at(-90), quiet) == 0);                                 // nothing known yet
    CHECK_NEAR(f.next(at(-30), sung), 12.5, 0.1);                       // to -17.5 at once
    CHECK_NEAR(f.next(at(-90), quiet), 12.5, 0.1);                      // pauses and noise change nothing
    CHECK_NEAR(f.next(at(-40), quiet), 12.5, 0.1);
    float last = 12.5f;
    for (int i = 0; i < 200; ++i) { const float g = f.next(at(-24), sung); CHECK_OP(std::abs(g - last), <, 0.7); last = g; }
    CHECK_NEAR(last, 6.5, 0.2);
    LoudnessFollower g;
    CHECK_OP(g.next(at(-66), sung), <=, 30);
}
TEST(hsvc_singer_matches_the_original) {
    const Vec hz = ref("sing_hz"), sure = ref("clean_sure"), noise = ref("noise"), filters = ref("filters"), prosody = ref("prosody"), source = ref("source"), sound = ref("sound");
    const auto e = louds(ref("energy8"), ref("high8"));
    HsvcSinger s;
    Vec p, q, y;
    for (size_t a = 0; a < hz.size(); a += T) {
        const auto in = s.begin(cut(hz, a, T), cut(sure, a, T), {e.begin() + long(a), e.begin() + long(a + T)}, cut(noise, a * 480, T * 480));
        p.insert(p.end(), in.prosody.begin(), in.prosody.end());
        q.insert(q.end(), in.source.begin(), in.source.end());
        const Vec z = s.finish(&filters[a / T * FLAT.size()]);
        y.insert(y.end(), z.begin(), z.end());
    }
    CHECK_OP(furthest(p, prosody), <, 1e-3);
    CHECK_OP(off(q, source), <, 0.002);
    CHECK_OP(off(y, sound), <, 0.005);
}
TEST(hsvc_singer_has_no_seams) {
    HsvcSinger s;
    Vec y;
    for (unsigned i = 0; i < 8; ++i) { const Vec z = sing(s, 220, -20, i + 1); y.insert(y.end(), z.begin(), z.end()); }
    CHECK_NEAR(pitch_hz(part(y, 0.5f, 1.2f)), 220, 1);
    const Vec steady = part(y, 0.4f, 1.2f);
    float most = 0, seam = 0;
    for (size_t i = 1; i < steady.size(); ++i) {
        const float step = std::abs(steady[i] - steady[i - 1]);
        ((i + size_t(0.4f * SR)) % (T * 480) < 2 ? seam : most) = std::max((i + size_t(0.4f * SR)) % (T * 480) < 2 ? seam : most, step);
    }
    CHECK_OP(seam, <=, most);
}
TEST(hsvc_singer_is_silent_in_silence_and_starts_afresh) {
    HsvcSinger s;
    for (int i = 0; i < 4; ++i) sing(s, 220, -20);
    s.restart();
    CHECK_OP(peak(sing(s, 0, -100)), <, 1e-4);                          // nothing left of the old sound
    HsvcSinger a, b;
    sing(a, 300, -20);
    a.restart();
    const Vec x = sing(a, 200, -20), y = sing(b, 200, -20);
    CHECK(furthest(x, y) == 0);
}
TEST(hsvc_singer_is_quick) {
    HsvcSinger s;
    sing(s, 220, -20);
    const auto t = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; ++i) sing(s, 220, -20);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count() / 20;
    std::printf("       160 ms of singing took %.1f ms\n", ms);
    CHECK_OP(ms, <, 25);
}
