// Voices that remember what they sang (HSVC): in the live stage with a stand-in, and the real networks.
//   KV_TEST_HSVC=<voice.pth> KV_TEST_CARD=1   runs the real one on the graphics card
#include "check.h"
#include "fake_voice.h"
#include "signals.h"
#include "dsp/chain.h"
#include "dsp/pitch.h"
#include "voice/hsvc.h"
#include "voice/hsvc_sing.h"
#include "voice/model.h"
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace {
struct Rig {
    Params p;
    std::shared_ptr<FakeFlow::Knobs> c = std::make_shared<FakeFlow::Knobs>();
    VoiceStage s{p};
    int speed_seen = 0, ahead_seen = -1;
    explicit Rig(int speed = 1, bool smooth = false) {
        p.set(P::voice_speed, float(speed));
        p.set(P::voice_smooth, smooth);
        s.choose([this](VoiceStage::Cut cut) { speed_seen = cut.chunk_ms; ahead_seen = cut.ahead_ms; return std::make_unique<FakeFlow>(c, std::min(cut.chunk_ms, 160), 20); });
        CHECK(wait_for(s, VoiceStage::ready));
        c->calls = c->afresh = 0;
        c->steps.clear();
    }
    Vec feed(const Vec& in, const std::function<VoiceStage::Pitch(int)>& pitch = [](int) { return VoiceStage::Pitch{200}; }, bool wait = true) {
        Vec out(in.size());
        for (size_t i = 0; i + 480 <= in.size(); i += 480) {
            s.process(&in[i], 480, pitch(int(i / 480)), &out[i]);
            if (wait) s.settle();
        }
        return out;
    }
};
Vec ref(const char* name) {
    std::ifstream f(std::filesystem::path("build/hsvc-ref") / name, std::ios::binary | std::ios::ate);
    if (!f) throw SkipTest{"no build/hsvc-ref"};
    Vec v(size_t(f.tellg()) / 4);
    f.seekg(0);
    f.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * 4));
    return v;
}
VoiceFile own() {
    const char* p = std::getenv("KV_TEST_HSVC");
    if (!p) throw SkipTest{"set KV_TEST_HSVC to an HSVC voice file"};
    auto r = read_pth(p);
    if (r.index()) throw std::runtime_error(std::get<1>(r).text);
    return std::move(std::get<0>(r));
}
bool card() { return std::getenv("KV_TEST_CARD") != nullptr; }
std::unique_ptr<HsvcVoice> open(const VoiceFile& f, int ms = 160) {
    auto r = HsvcVoice::open(f, "voice", ms, false, card());
    if (r.index()) throw std::runtime_error(std::get<1>(r).text);
    return std::move(std::get<0>(r));
}
}

TEST(a_voice_that_remembers_comes_out_unbroken) {
    for (const int speed : {0, 1, 2}) {
        Rig r(speed);
        const Vec in = noise(1.6f, -20, 7), out = r.feed(in);
        CHECK(r.c->right_sizes && r.c->afresh == 1);
        CHECK(r.speed_seen == (80 << speed));
        const long late = std::lround(r.s.delay_ms() * 48);              // what the app says the delay is, to the sample
        float most = 0;
        for (size_t i = 33600; i < in.size(); ++i) most = std::max(most, std::abs(out[i] - in[i - size_t(late)]));
        CHECK_OP(most, <, 1e-6);
        CHECK(r.s.late_chunks() == 0);
    }
}
TEST(a_voice_that_remembers_hears_the_right_steps) {
    Rig r;
    r.p.set(P::voice_speed, 1);
    r.feed(silence(1), [](int i) { return VoiceStage::Pitch{float(100 + i), float(i % 7), i % 2 == 0}; });
    std::lock_guard g(r.c->lock);
    CHECK(r.c->steps.size() == 96);
    for (size_t i = 0; i < std::min<size_t>(r.c->steps.size(), 80); ++i) {      // the app hears a pitch 20 ms late
        const auto& s = r.c->steps[i];
        CHECK(s.hz == float(102 + i) && s.times == float((i + 2) % 7) && s.exact == ((i + 2) % 2 == 0));
    }
}
TEST(a_late_chunk_of_a_voice_that_remembers_fades_and_starts_afresh) {
    Rig r;
    const Vec in = sine(200, 4, -12);
    const Vec a = r.feed(part(in, 0, 1));
    r.c->hold = true;
    const Vec b = r.feed(part(in, 1, 1.8f), [](int) { return VoiceStage::Pitch{200}; }, false);
    r.c->hold = false;
    r.s.settle();
    const Vec c = r.feed(part(in, 1.8f, 4)), all = join({a, b, c});
    CHECK_OP(r.s.late_chunks(), >=, 1);
    CHECK_OP(r.c->afresh.load(), >=, 2);
    CHECK_OP(level_db(part(b, 0.6f, 0.8f)), <, -80);                     // silence, not the real voice
    CHECK_NEAR(level_db(part(c, 1.2f, 2.2f)), -12, 0.5);
    CHECK_OP(max_step(all), <, 0.012);                                   // a 200 Hz tone moves 0.0066 a sample
}
TEST(smoother_words_reach_a_voice_that_remembers) { Rig r(1, true); CHECK(r.ahead_seen > 0); Rig q(1, false); CHECK(q.ahead_seen == 0); }

TEST(problems_with_hsvc_voices_are_explained) {
    VoiceFile f;
    f.hsvc = true;
    f.rate = 48000;
    f.build = "hop_in=480";
    const auto why = [&](const char* folder) { auto r = HsvcVoice::open(f, folder, 160, false, false); return r.index() ? std::get<1>(r).text : std::string("it opened"); };
    const auto has = [](const std::string& s, const char* part) { return s.find(part) != s.npos; };
    CHECK(has(why("build/no such folder"), "voice folder is missing"));
    CHECK(has(why("tests/data"), "only has the parts for RVC"));                 // a voice folder from before HSVC
    if (!std::filesystem::exists("voice/hsvc_sing.txt")) throw SkipTest{"no voice folder"};
    CHECK(has(why("voice"), "different"));
    std::ifstream list("voice/hsvc_sing.txt");
    std::getline(list, f.build);
    CHECK(has(why("voice"), "missing"));                                 // no weights at all
}
TEST(autotune_reaches_an_hsvc_voice) {
    const VoiceFile f = own();
    if (!card()) throw SkipTest{"set KV_TEST_CARD=1 to use the graphics card"};
    const Vec x = ref("clip48");
    float off[2];
    for (const bool tuned : {false, true}) {
        Params p;
        p.set(P::voice_speed, 1);
        p.set(P::tune_on, tuned);
        p.set(P::tune_ms, 0);
        p.set(P::tune_amount, 1);
        VoiceStage s{p};
        s.choose(voice_from(std::getenv("KV_TEST_HSVC"), "voice"));
        while (s.state() == VoiceStage::loading) std::this_thread::sleep_for(20ms);
        CHECK(s.error() == "");
        Chain c(p, &s);
        PitchDetector d;
        std::vector<float> away, in = join({x, x, x, silence(0.5f)}), l(960), m(960), mono(480);
        for (size_t i = 0; i + 480 <= in.size(); i += 480) {
            c.process(&in[i], 480, l.data(), m.data());
            s.settle();
            for (size_t k = 0; k < 480; ++k) mono[k] = l[2 * k];
            if (const float h = d.process(mono.data(), 480); h > 0) { const float n = hz_to_midi(h); away.push_back(100 * std::abs(n - std::round(n))); }
        }
        CHECK(away.size() > 100);
        std::nth_element(away.begin(), away.begin() + long(away.size() / 2), away.end());
        off[tuned] = away[away.size() / 2];
    }
    std::printf("       typically %.0f cents beside a note, and %.0f with autotune\n", off[0], off[1]);
    CHECK_OP(off[1], <, 12);
    CHECK_OP(off[1], <, off[0] / 2);
}

TEST(hsvc_network_matches_the_original) {
    const VoiceFile f = own();
    Vec content = ref("content"), prosody = ref("prosody"), source = ref("source"), want = ref("filters"), got;
    const auto v = open(f);
    for (size_t i = 0; i < 15; ++i) {
        const auto cut = [&](const Vec& x) { const size_t n = x.size() / 15; return Vec(x.begin() + long(i * n), x.begin() + long((i + 1) * n)); };
        Vec c = cut(content), p = cut(prosody), s = cut(source);
        const Vec y = v->filters(c, p, s);
        got.insert(got.end(), y.begin(), y.end());
    }
    CHECK(got.size() == want.size());
    double e = 0, s = 0;
    for (size_t i = 0; i < std::min(got.size(), want.size()); ++i) { e += std::pow(got[i] - want[i], 2); s += std::pow(want[i], 2); }
    std::printf("       off by %.5f %%\n", 100 * std::sqrt(e / s));
    CHECK_OP(std::sqrt(e / s), <, card() ? 0.01 : 0.001);
}
TEST(hsvc_voice_sings_what_it_hears) {
    const VoiceFile f = own();
    const Vec x = ref("clip48"), hz = ref("clean_hz");
    const auto v = open(f);
    Vec y, padded = join({Vec(2010 * 48, 0.0f), x, silence(0.5f)});
    double took = 0;
    int chunks = 0;
    for (int i = -4; i < 14; ++i) {                                      // the first runs only warm it up
        const size_t at = size_t(std::max(i, 0)) * 7680;
        const auto t = std::chrono::steady_clock::now();
        const Vec z = v->sing(Vec(padded.begin() + long(at), padded.begin() + long(at + 2010 * 48 + 7680 + 960)), std::vector<Converter::Step>(16, {0, 0.5f, false}), i <= 0);
        if (i > 0) { took += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); ++chunks; }
        CHECK(z.size() == 7680 && all_finite(z));
        if (i >= 0) y.insert(y.end(), z.begin(), z.end());
    }
    std::printf("       %.1f ms for each 160 ms\n", took / chunks);
    PitchDetector d;
    int right = 0, wrong = 0;
    for (size_t i = 0; i + 480 <= y.size(); i += 480) {
        const float h = d.process(&y[i], 480);
        const int step = int(i / 480) - 7;                               // 47.5 ms from the voice, 20 from the detector
        if (step < 20 || step > 210 || h <= 0) continue;
        if (hz[size_t(step)] <= 0 || hz[size_t(step - 2)] <= 0 || hz[size_t(step + 2)] <= 0) continue;
        (std::abs(cents(h, hz[size_t(step)] / 2)) < 70 ? right : wrong)++;
    }
    std::printf("       pitch right in %d steps, wrong in %d\n", right, wrong);
    CHECK_OP(right, >=, 60);                                             // 73 steps of this clip are sung
    CHECK_OP(wrong, <, right / 10);
}
