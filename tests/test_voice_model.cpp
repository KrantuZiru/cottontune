// The real model code. These need voice/ and build/voice-ref/ (see tools/make_templates.py), so most run only when asked:
//   KV_TEST_VOICE=<your voice.pth>   compares with PyTorch, on the processor
//   KV_TEST_CARD=1                   the same on the graphics card
#include "check.h"
#include "temp.h"
#include "signals.h"
#include "voice/model.h"
#include <windows.h>
#include <dxgi1_4.h>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <thread>

namespace {
namespace fs = std::filesystem;
using Floats = std::vector<float>;
const fs::path REF = "build/voice-ref";

Floats load(const fs::path& p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error("no " + p.string());
    Floats v(size_t(f.tellg()) / 4);
    f.seekg(0);
    f.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * 4));
    return v;
}
VoiceFile voice(const fs::path& p) {
    auto r = read_pth(p);
    if (r.index()) throw std::runtime_error(std::get<1>(r).text);
    return std::move(std::get<0>(r));
}
std::unique_ptr<VoiceModel> model(const VoiceFile& f, int ms, bool card) {
    auto r = VoiceModel::open(f, "voice", ms, card);
    if (r.index()) throw std::runtime_error(std::get<1>(r).text);
    return std::move(std::get<0>(r));
}
// How far it is from PyTorch's answer, as a share of the sound
double difference(const std::string& name, const VoiceFile& f, int ms, bool card) {
    const auto part = [&](const char* s) { return load(REF / (name + "." + s)); };
    Floats noise = part("noise"), hiss = part("hiss");
    const Floats want = part("sound"), got = model(f, ms, card)->convert(part("audio"), part("hz"), noise, hiss);
    CHECK(got.size() == want.size());
    double e = 0, s = 0;
    for (size_t i = 0; i < std::min(got.size(), want.size()); ++i) { e += std::pow(got[i] - want[i], 2); s += std::pow(want[i], 2); }
    return std::sqrt(e / s);
}
const char* own() {
    const char* p = std::getenv("KV_TEST_VOICE");
    if (!p) throw SkipTest{"set KV_TEST_VOICE to a voice file"};
    return p;
}
void needs_card() { if (!std::getenv("KV_TEST_CARD")) throw SkipTest{"set KV_TEST_CARD=1 to use the graphics card"}; }
VoiceFile made_up() {
    VoiceFile f;
    f.version = 2; f.rate = 40000;
    f.build = "192 192 768 2 6 3 1 [3,7,11] [[1,3,5],[1,3,5],[1,3,5]] [10,10,2,2] 512 [16,16,4,4] 256 40000";
    return f;
}
std::string why(const VoiceFile& f, const fs::path& folder) { auto r = VoiceModel::open(f, folder, 80, false); return r.index() ? std::get<1>(r).text : ""; }
bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }
void small_model_files(const fs::path& to) { for (const char* n : {"onnxruntime.dll", "DirectML.dll"}) std::ofstream(to / n) << "not a library"; }
}

TEST(templates_match_original_own_voice) { const VoiceFile f = voice(own()); CHECK_OP(difference("own", f, 80, false), <, 0.01); }
TEST(templates_match_original_v1) { own(); CHECK_OP(difference("v1_32000_pitch", voice(REF / "v1_32000_pitch.pth"), 80, false), <, 0.01); }
TEST(templates_match_original_without_pitch) { own(); CHECK_OP(difference("v2_48000_plain", voice(REF / "v2_48000_plain.pth"), 160, false), <, 0.01); }

TEST(card_matches_original) {
    needs_card();
    CHECK_OP(difference("own", voice(own()), 80, true), <, 0.03);
    CHECK_OP(difference("v1_32000_pitch", voice(REF / "v1_32000_pitch.pth"), 80, true), <, 0.03);
    CHECK_OP(difference("v2_48000_plain", voice(REF / "v2_48000_plain.pth"), 160, true), <, 0.03);
}

TEST(card_is_quick_enough) {
    needs_card();
    const auto now = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    const double a = now();
    const VoiceFile f = voice(own());
    const double b = now();
    const auto m = model(f, 80, true);
    const double c = now();
    const Floats audio = load(REF / "own.audio"), hz = load(REF / "own.hz");
    for (int i = 0; i < 5; ++i) m->convert(audio, hz);
    const double d = now();
    for (int i = 0; i < 50; ++i) m->convert(audio, hz);
    std::printf("       read %.0f ms, open %.0f ms, first five %.0f ms, then %.1f ms each\n", b - a, c - b, d - c, (now() - d) / 50);
    CHECK_OP((now() - d) / 50, <, 40);
}

TEST(a_voice_that_cannot_load_says_why) {
    Params p;
    VoiceStage s{p};
    s.choose(voice_from("tests/data/vocoder.pth", "voice"));
    for (int i = 0; i < 100 && s.state() == VoiceStage::loading; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(s.state() == VoiceStage::failed);
    CHECK(has(s.error(), "RefineGAN"));
}

struct Timed : Converter {                                          // notes how long each chunk takes
    std::unique_ptr<Converter> real;
    std::shared_ptr<Floats> took;
    Timed(std::unique_ptr<Converter> r, std::shared_ptr<Floats> t) : real(std::move(r)), took(std::move(t)) { took->reserve(100000); }
    int rate() const override { return real->rate(); }
    Floats convert(const Floats& a, const Floats& hz) override {
        const auto t = std::chrono::steady_clock::now();
        Floats y = real->convert(a, hz);
        took->push_back(std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t).count());
        return y;
    }
    std::optional<Flow> flow() const override { return real->flow(); }
    Floats sing(const Floats& a, const std::vector<Step>& steps, bool afresh) override {
        const auto t = std::chrono::steady_clock::now();
        Floats y = real->sing(a, steps, afresh);
        took->push_back(std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t).count());
        return y;
    }
};

// The whole way at true speed, as when singing: a recorded phrase through the effects and the real model.
TEST(own_voice_live_on_the_card) {
    needs_card();
    Params p;
    VoiceStage s{p};
    if (const char* k = std::getenv("KV_TEST_SPEED")) p.set(P::voice_speed, float(std::atoi(k)));
    p.set(P::voice_smooth, std::getenv("KV_TEST_SMOOTH") != nullptr);
    const auto took = std::make_shared<Floats>();
    s.choose([took, load = voice_from(own(), "voice")](VoiceStage::Cut ms) { return std::make_unique<Timed>(load(ms), took); });
    while (s.state() == VoiceStage::loading) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(s.error() == "");
    Chain c(p, &s);
    const Floats phrase = load("build/spike/p48.raw");
    const size_t seconds = std::getenv("KV_TEST_SECONDS") ? size_t(std::atoi(std::getenv("KV_TEST_SECONDS"))) : 10;
    Floats out;
    double most = 0;
    int late = 0;
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    for (size_t i = 0; i < seconds * 100; ++i) {                    // 10 ms at a time
        std::this_thread::sleep_until(start + std::chrono::milliseconds(10 * i));
        const auto t = Clock::now();
        const size_t at = i * 480 % (phrase.size() / 480 * 480);
        if (const int n = s.late_chunks(); n != late) { late = n; std::printf("       late at %.2f s, delay now %.0f ms\n", double(i) / 100, s.delay_ms()); }
        const Out o = render(c, Floats(phrase.begin() + long(at), phrase.begin() + long(at + 480)));
        most = std::max(most, std::chrono::duration<double, std::milli>(Clock::now() - t).count());
        const Floats l = left(o.main);
        out.insert(out.end(), l.begin(), l.end());
    }
    std::printf("       %zu s: %d late chunks, voice delay %.0f ms, busiest 10 ms of sound took %.2f ms\n", seconds, s.late_chunks(), s.delay_ms(), most);
    const size_t warm = 6;
    std::printf("       getting ready:");
    for (size_t i = 0; i < warm; ++i) std::printf(" %.0f", (*took)[i]);
    std::printf(" ms; first chunks:");
    for (size_t i = warm; i < warm + 12; ++i) std::printf(" %.0f", (*took)[i]);
    Floats all(took->begin() + warm, took->end());
    double sum = 0;
    for (float x : all) sum += x;
    std::sort(all.begin(), all.end());
    std::printf(" ms\n       average %.1f ms, slowest 1%% %.1f, worst %.1f\n", sum / double(all.size()), all[all.size() * 99 / 100], all.back());
    CHECK(s.late_chunks() <= int(seconds / 10));
    CHECK_OP(level_db(part(out, 1, float(seconds))), >, -40);
    std::ofstream("build/voice-ref/live.raw", std::ios::binary).write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size() * 4));
}

TEST(problems_with_the_voice_folder_are_explained) {
    Temp t;
    CHECK(has(why(made_up(), t.dir / "nothing"), "voice folder"));
    small_model_files(t.dir);
    CHECK(has(why(made_up(), t.dir), "voice folder"));
}

TEST(voices_built_differently_are_refused) {
    if (!fs::exists("voice/v2_40000_pitch.txt")) throw SkipTest{"no voice folder"};
    VoiceFile f = made_up();
    CHECK(has(why(f, "voice"), "missing"));                                    // no weights at all
    f.build = "192 192 768 2 6 3 1 [3] [[1,3,5]] [10,10,2,2] 256 [16,16,4,4] 256 40000";
    CHECK(has(why(f, "voice"), "different"));
    f = made_up(); f.rate = 22050;
    CHECK(has(why(f, "voice"), "22050"));
}

// Graphics memory this program holds, in MB
static double card_memory() {
    static const auto make = reinterpret_cast<HRESULT(WINAPI*)(REFIID, void**)>(reinterpret_cast<void*>(GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1")));
    IDXGIFactory1* f = nullptr;
    if (!make || FAILED(make(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&f)))) throw std::runtime_error("no DXGI");
    double sum = 0;
    IDXGIAdapter1* a = nullptr;
    for (UINT i = 0; f->EnumAdapters1(i, &a) == S_OK; ++i) {
        IDXGIAdapter3* b = nullptr;
        DXGI_QUERY_VIDEO_MEMORY_INFO m{};
        if (SUCCEEDED(a->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(&b)))) {
            if (SUCCEEDED(b->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &m))) sum += double(m.CurrentUsage) / 1048576;
            b->Release();
        }
        a->Release();
    }
    f->Release();
    return sum;
}
TEST(loading_and_clearing_voices_gives_the_memory_back) {
    const char* p = own();
    needs_card();
    Params params;
    VoiceStage s(params);
    const double before = card_memory();
    double held = 0, most_left = 0;
    for (int i = 0; i < 20; ++i) {
        s.choose(voice_from(p, "voice"));
        while (s.state() == VoiceStage::loading) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        CHECK(s.state() == VoiceStage::ready);
        held = std::max(held, card_memory());
        s.clear();
        s.settle();
        most_left = std::max(most_left, card_memory() - before);
    }
    std::printf("       before %.0f MB, with a voice at most %.0f MB, left behind at most %.0f MB, at the end %.0f MB\n", before, held, most_left, card_memory() - before);
    CHECK_OP(card_memory() - before, <, 50);
    CHECK_OP(held, <, std::get<VoiceFile>(read_pth(p)).hsvc ? 2300 : 1500);
}
