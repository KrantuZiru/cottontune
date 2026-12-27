// Changing the voice live, with a stand-in for the model: the mic sings 220 Hz and the new voice 500 Hz, so any
// 220 Hz at the cable is the real voice slipping out.
#include "check.h"
#include "signals.h"
#include "audio/engine.h"
#include "audio/fake.h"
#include "fake_voice.h"
#include <atomic>
#include <chrono>
#include <numbers>
#include <stdexcept>
#include <thread>

namespace {
using namespace std::chrono_literals;

struct Rig {
    Params p;
    std::shared_ptr<VoiceKnobs> c = std::make_shared<VoiceKnobs>();
    VoiceStage stage{p};
    std::unique_ptr<Chain> chain = std::make_unique<Chain>(p, &stage);
    ~Rig() { c->hold = false; }
    void choose() { stage.choose(loads(c)); CHECK(wait_for(stage, VoiceStage::ready)); }
    Out feed(const Vec& in, bool settle = true) {                      // 10 ms at a time, the worker keeping up
        Out o;
        for (size_t i = 0; i < in.size(); i += 480) {
            const Out k = render(*chain, Vec(in.begin() + long(i), in.begin() + long(std::min(in.size(), i + 480))));
            o.main.insert(o.main.end(), k.main.begin(), k.main.end());
            o.monitor.insert(o.monitor.end(), k.monitor.begin(), k.monitor.end());
            if (settle) stage.settle();
        }
        return o;
    }
};
float real_voice(const Vec& lr) { return band_db(left(lr), 215, 225); }
float quietest(const Vec& v) { float q = 0; for (size_t i = 0; i + 480 <= v.size(); i += 480) q = std::min(q, level_db(Vec(v.begin() + long(i), v.begin() + long(i + 480)))); return q; }
const Vec MIC = sine(220, 1, -12);
float steepest() { return max_step(sine(500, 0.1f, -12.04f)); }
}

TEST(quick_is_the_normal_voice_speed) {
    Rig r;
    r.choose();
    CHECK(r.c->chunk_ms == 80);
}

TEST(new_voice_replaces_the_real_one) {
    Rig r;
    r.choose();
    r.feed(MIC);
    const Vec v = r.feed(MIC).main;
    CHECK_NEAR(pitch_hz(left(v)), 500, 0.5);
    CHECK_NEAR(level_db(left(v)), -12, 0.3);
    CHECK_OP(real_voice(v), <, -80);
    CHECK(r.stage.late_chunks() == 0);
}

// Everything that can go wrong while a voice is chosen, one after the other. Gives all that reached the cable.
static Vec troubles(bool effects, float sign, float& delay) {
    Rig r;
    if (effects) for (P s : {P::tune_on, P::layers_on, P::echo_on, P::reverb_on}) r.p.set(s, 1);
    for (P s : {P::doubles, P::octave, P::harm_up, P::echo_mix, P::reverb_mix}) r.p.set(s, 0.5f);
    r.p.set(P::key_root, 9);
    Vec mic = MIC, all;
    for (float& x : mic) x *= sign;
    const auto sing = [&](float seconds, bool settle) {
        const Vec v = r.feed(part(mic, 0, seconds), settle).main;
        all.insert(all.end(), v.begin(), v.end());
        return v;
    };
    const auto slowly = [](std::shared_ptr<VoiceKnobs> c, std::atomic<bool>& go) {
        return [c, &go](VoiceStage::Cut ms) { while (!go) std::this_thread::sleep_for(1ms); return loads(c)(ms); };
    };
    std::atomic<bool> go{false}, go2{false};
    r.stage.choose(slowly(r.c, go));
    r.chain = std::make_unique<Chain>(r.p, &r.stage);
    CHECK(peak(sing(0.5f, false)) == 0);                       // loading, from the very first sample
    go = true;
    CHECK(wait_for(r.stage, VoiceStage::ready));
    r.stage.settle();
    sing(1, true);
    delay = r.stage.delay_ms();
    r.c->hold = true;
    sing(0.7f, false);                                         // too slow
    r.c->hold = false;
    r.stage.settle();
    sing(0.75f, true);
    const auto second = std::make_shared<VoiceKnobs>();
    r.stage.choose(slowly(second, go2));                       // another voice, in the middle of a chunk
    sing(1, false);
    go2 = true;
    CHECK(wait_for(r.stage, VoiceStage::ready));
    r.stage.settle();
    sing(1, true);
    delay += r.stage.delay_ms();
    second->breaks = true;                                     // the model fails
    sing(1, true);
    CHECK(r.stage.state() == VoiceStage::failed && r.stage.error() == "the card went away");
    if (!effects) CHECK(peak(sing(1, true)) == 0);
    r.stage.choose([](int) -> std::unique_ptr<Converter> { throw std::runtime_error("no such file"); });
    CHECK(wait_for(r.stage, VoiceStage::failed));
    CHECK(r.stage.error() == "no such file");
    sing(1, true);
    if (!effects) CHECK_OP(real_voice(all), <, -80);
    return all;
}

// The stand-in never listens to the mic, so turning the mic's sound upside down may change nothing at all.
TEST(real_voice_never_leaks) {
    for (const bool effects : {false, true}) {
        Vec a, b;
        float da = 0, db = 1;
        for (int tries = 0; tries < 5 && da != db; ++tries) { a = troubles(effects, 1, da); b = troubles(effects, -1, db); }   // a busy PC can shift the timing
        CHECK(da == db && a.size() == b.size());
        for (size_t i = 0; i < a.size(); ++i) a[i] -= b[i];
        CHECK_OP(peak(a), <, 1e-4);
    }
}

TEST(choosing_a_voice_while_singing_fades_the_real_one_out) {
    Rig r;
    const Vec before = left(r.feed(MIC).main);
    std::atomic<bool> go{false};
    r.stage.choose([&go, c = r.c](VoiceStage::Cut ms) { while (!go) std::this_thread::sleep_for(1ms); return loads(c)(ms); });
    const Vec after = left(r.feed(MIC, false).main);
    CHECK_OP(max_step(join({before, after})), <=, 1.5f * steepest());
    CHECK(peak(part(after, 0.03f, 1)) == 0);                            // still loading: nothing at all
    go = true;
    CHECK(wait_for(r.stage, VoiceStage::ready));
}

TEST(off_and_bypass_send_real_voice) {
    Rig r;
    r.choose();
    r.feed(MIC);
    r.p.set(P::bypass, 1);
    r.feed(part(MIC, 0, 0.1f));
    CHECK_NEAR(pitch_hz(left(r.feed(MIC).main)), 220, 0.2);
    r.p.set(P::bypass, 0);
    r.feed(part(MIC, 0, 0.1f));
    const Vec new_voice = r.feed(MIC).main;
    CHECK_NEAR(pitch_hz(left(new_voice)), 500, 0.5);
    r.stage.clear();
    CHECK(r.stage.state() == VoiceStage::off);
    Vec off = r.feed(part(MIC, 0, 0.1f), false).main;                  // while the worker clears up, the sound goes on
    const Vec rest = r.feed(part(MIC, 0.1f, 1)).main;
    off.insert(off.end(), rest.begin(), rest.end());
    CHECK_OP(max_step(left(join({new_voice, off}))), <=, 1.5f * steepest());
    CHECK_NEAR(pitch_hz(part(left(off), 0.1f, 1)), 220, 0.2);
    CHECK_NEAR(level_db(part(left(off), 0.1f, 1)), -12, 0.1);
}

TEST(late_chunk_gives_silence_then_recovers) {
    Rig r;
    r.choose();
    const Vec a = r.feed(join({MIC, MIC})).main;
    const float delay = r.stage.delay_ms();
    r.c->hold = true;
    const Vec b = r.feed(part(MIC, 0, 0.5f), false).main;
    const int late = r.stage.late_chunks();
    CHECK(late >= 3 && late <= 7);
    CHECK(peak(part(left(b), 0.3f, 0.5f)) == 0);
    r.c->hold = false;
    const Vec c = r.feed(join({MIC, MIC})).main;
    CHECK_OP(r.stage.late_chunks(), <=, late + 2);
    CHECK_OP(max_step(left(join({a, b, c}))), <=, 1.5f * steepest());    // fades, no clicks
    CHECK_NEAR(level_db(part(left(c), 0.5f, 2)), -12, 0.3);
    CHECK_OP(quietest(part(left(c), 0.5f, 2)), >, -14);
    CHECK_OP(r.stage.delay_ms(), >, delay);                             // leaves more time from now on
    CHECK_OP(r.stage.delay_ms(), <=, delay + 40);
}

TEST(a_chunk_that_is_a_little_late_only_happens_once) {
    Rig r;
    r.choose();
    r.feed(MIC);
    for (int k = 0; k < 12; ++k) {                                      // from now on every chunk takes 30 ms
        r.feed(part(MIC, 0, 0.05f));
        r.c->hold = true;
        r.feed(part(MIC, 0, 0.03f), false);
        r.c->hold = false;
        r.stage.settle();
    }
    CHECK_OP(r.stage.late_chunks(), <=, 2);
}

TEST(a_little_late_adds_only_a_little_delay) {
    Rig r;
    r.choose();
    r.feed(MIC);
    const float before = r.stage.delay_ms();                            // 15 ms are left for the worker
    r.feed(part(MIC, 0, 0.07f));
    while (int(r.stage.late_chunks()) == 0) {                           // hold one chunk until it has just missed its time
        r.c->hold = true;
        r.feed(part(MIC, 0, 0.01f), false);
    }
    r.c->hold = false;
    r.stage.settle();
    const Vec v = left(r.feed(MIC).main);
    CHECK_OP(r.stage.delay_ms() - before, >=, 5);
    CHECK_OP(r.stage.delay_ms() - before, <=, 16);
    CHECK(r.stage.late_chunks() == 1);
    CHECK_NEAR(level_db(part(v, 0.2f, 1)), -12, 0.3);
}

TEST(chunks_join_without_clicks) {
    for (const float tone : {500.0f, 90.0f}) {
        Rig r;
        r.c->tone = tone;
        r.choose();
        r.feed(MIC);
        Vec in;
        for (int i = 0; i < 10; ++i) in.insert(in.end(), MIC.begin(), MIC.end());
        const Vec v = left(r.feed(in).main);
        CHECK_OP(max_step(v), <=, 1.5f * max_step(sine(tone, 0.1f, -12.04f)));
        CHECK_NEAR(level_db(v), -12.04, 0.3);
        if (tone > 100) CHECK_OP(quietest(v), >, -13);
    }
}

TEST(tune_and_pitch_reach_model) {
    Rig r;
    r.p.set(P::tune_on, 1); r.p.set(P::tune_ms, 0); r.p.set(P::tune_amount, 1);
    r.p.set(P::voice_pitch, 12);
    r.choose();
    const float sharp = 220 * std::exp2(0.4f / 12);
    r.feed(join({voice(sharp, 1), voice(sharp, 1)}));
    CHECK_NEAR(cents(r.c->last_hz, 440), 0, 10);
    CHECK_NEAR(cents(r.c->first_hz, 440), 0, 10);
    r.p.set(P::tune_on, 0);
    r.p.set(P::voice_pitch, 0);
    r.feed(join({voice(sharp, 1), voice(sharp, 1)}));
    CHECK_NEAR(cents(r.c->last_hz, sharp), 0, 5);
    r.feed(silence(1.5f));
    CHECK(r.c->last_hz == 0 && r.c->first_hz == 0);
}

TEST(tune_is_not_applied_twice) {
    Rig r;
    r.p.set(P::tune_ms, 0); r.p.set(P::tune_amount, 1);
    r.choose();
    const Vec in = voice(220 * std::exp2(0.4f / 12), 2);
    r.feed(in);
    const float delay = r.chain->delay_ms();
    r.p.set(P::tune_on, 1);
    r.feed(in);
    CHECK_NEAR(cents(pitch_hz(part(left(r.feed(in).main), 0.5f, 1.5f)), 500), 0, 2);
    CHECK(r.chain->delay_ms() == delay);                                // the shifter's 32 ms are not added
}

TEST(layers_follow_the_new_voice) {
    Rig r;
    r.p.set(P::layers_on, 1); r.p.set(P::octave, 1);
    r.choose();
    r.feed(join({MIC, MIC}));
    // the layer needs the pitch of the new voice, which the real model takes from what it is told: 220 up to 500 Hz
    r.p.set(P::voice_pitch, 12 * std::log2(500.0f / 220));
    r.feed(join({MIC, MIC}));
    const Vec v = left(r.feed(join({MIC, MIC})).main);
    CHECK_OP(band_db(v, 240, 260), >, -30);
    CHECK_OP(band_db(v, 105, 115), <, -60);
}

TEST(low_delay_monitor_is_plain_voice) {
    Rig r;
    r.p.set(P::monitor_on, 1); r.p.set(P::monitor_low_delay, 1);
    r.choose();
    r.feed(MIC);
    const Out o = r.feed(MIC);
    CHECK_NEAR(pitch_hz(left(o.monitor)), 220, 0.2);
    CHECK_NEAR(pitch_hz(left(o.main)), 500, 0.5);
    r.p.set(P::monitor_low_delay, 0);
    r.feed(MIC);
    CHECK_NEAR(pitch_hz(left(r.feed(MIC).monitor)), 500, 0.5);
}

TEST(voice_off_costs_nothing) {
    Params p;
    for (P s : {P::tune_on, P::layers_on, P::comp_on}) p.set(s, 1);
    p.set(P::doubles, 0.5f);
    VoiceStage stage{p};
    Chain with(p, &stage), without(p);
    const Vec in = voice(230, 1);
    CHECK(render(with, in).main == render(without, in).main);
    CHECK(with.delay_ms() == without.delay_ms());
}

TEST(voice_delay_shown_is_true) {
    for (const int speed : {0, 1, 2}) {
        Rig r;
        r.c->echoes = true;
        r.p.set(P::voice_speed, float(speed));
        r.choose();
        CHECK(r.c->chunk_ms == 80 << speed);
        const Vec in = join({noise(2.013f, -20, 3), noise(0.5f, -20, 4)});
        const Vec v = left(r.feed(join({in, silence(0.6f)})).main);
        // where does the sound fit best?
        double best = -1;
        int at = 0;
        for (int lag = 0; lag < 28800; lag += 1) {
            double s = 0;
            for (int i = 48000; i < 48000 + 9600; i += 7) s += double(in[size_t(i)]) * v[size_t(i + lag)];
            if (s > best) { best = s; at = lag; }
        }
        CHECK_NEAR(at / 48.0, r.chain->delay_ms(), 2);
        CHECK_OP(r.chain->delay_ms(), <, (80 << speed) + 60);
    }
}

TEST(voice_speed_can_change_while_singing) {
    Rig r;
    r.choose();
    r.feed(MIC);
    r.p.set(P::voice_speed, 2);
    CHECK(soon([&] { return r.c->loads == 2; }));
    CHECK(wait_for(r.stage, VoiceStage::ready));
    CHECK(r.c->chunk_ms == 320);
    r.feed(MIC);
    const Vec v = r.feed(MIC).main;
    CHECK_NEAR(pitch_hz(left(v)), 500, 0.5);
}

TEST(slow_model_never_blocks_sound) {
    auto* fake = new FakeBackend;
    Engine e{std::unique_ptr<Backend>(fake)};
    fake->add({"mic", "Mic", 48000, 1}, false);
    fake->add({"cable", "CABLE Input", 48000, 2}, true);
    fake->feed("mic", MIC);
    e.route("mic", "cable", "");
    const auto c = std::make_shared<VoiceKnobs>();
    e.voice().choose(loads(c));
    CHECK(wait_for(e.voice(), VoiceStage::ready));
    e.start();
    for (int i = 0; i < 200; ++i) { fake->run(0.01); e.voice().settle(); }
    const Vec good = part(left(fake->heard("cable")), 1, 2);
    CHECK_NEAR(pitch_hz(good), 500, 0.5);
    CHECK_OP(band_db(good, 215, 225), <, -80);
    CHECK_NEAR(e.status().delay_ms, e.voice().delay_ms() + 40, 25);
    c->sleep_ms = 2000;
    const auto t = std::chrono::steady_clock::now();
    fake->run(3);
    CHECK(std::chrono::steady_clock::now() - t < 1900ms);
    CHECK(e.status().dropouts == 0);
    CHECK_OP(band_db(left(fake->heard("cable")), 215, 225), <, -80);
    c->sleep_ms = 0;
    // the cable is unplugged and comes back: nothing old, and still no real voice
    fake->remove("cable");
    fake->run(0.5);
    fake->add({"cable", "CABLE Input", 48000, 2}, true);
    for (int i = 0; i < 400; ++i) { fake->run(0.01); e.voice().settle(); }
    const Vec back = left(fake->heard("cable"));
    CHECK_OP(band_db(back, 215, 225), <, -80);
    CHECK_NEAR(pitch_hz(Vec(back.end() - 24000, back.end())), 500, 0.5);
}
