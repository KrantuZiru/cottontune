// "Ignore noises": key presses and desk bumps are as loud as soft singing, so a gate lets them in, and the new voice
// would make a word out of each. The stand-in voice sings all the time, so any sound at the cable is one that got in.
#include "app/view.h"
#include "fake_voice.h"
#include "model_rig.h"
#include <random>

namespace {
void ring(Vec& v, float at, float hz, float fall, float ms, float db) {          // something struck: a tone that dies away
    double turns = 0;
    const size_t from = size_t(at * SR), n = std::min(v.size() - from, size_t(ms * 8 * 48));
    for (size_t i = 0; i < n; ++i) {
        const float t = float(i) / 48;
        turns += hz * (1 + fall * std::exp(-t / 15)) / SR;
        v[from + i] += std::pow(10.0f, db / 20) * float(std::sin(2 * std::numbers::pi * turns)) * std::exp(-t / ms) * std::min(1.0f, t / 0.7f);
    }
}
void burst(Vec& v, float at, float ms, float db, unsigned seed) {
    const Vec x = noise(ms / 125, db + 3, seed);
    for (size_t i = 0; i < x.size(); ++i) v[size_t(at * SR) + i] += (x[i] - (i ? 0.7f * x[i - 1] : 0)) * std::exp(-float(i) / 48 / ms);
}
enum Noise { soft_key, loud_key, low_key, desk_bump, deep_bump, mouse, NOISES };
void add(Vec& v, Noise what, float at, unsigned seed) {
    std::mt19937 rng(seed);
    const auto any = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    switch (what) {
        case soft_key: burst(v, at, 4, -34, seed); ring(v, at, any(300, 900), 0, 8, -32); burst(v, at + any(0.06f, 0.1f), 3, -38, seed + 1); break;
        case loud_key: burst(v, at, 5, -20, seed); ring(v, at, any(300, 900), 0, 12, -18); ring(v, at, any(1800, 3500), 0, 6, -22);
                       burst(v, at + any(0.06f, 0.1f), 4, -26, seed + 1); break;
        case low_key: burst(v, at, 4, -24, seed); ring(v, at, any(140, 260), 0.1f, 30, -16); break;
        case desk_bump: burst(v, at, 3, -28, seed); ring(v, at, any(90, 160), 0.2f, 60, -14); ring(v, at, any(200, 400), 0, 25, -24); break;
        case deep_bump: ring(v, at, any(60, 110), 0.4f, 130, -6); ring(v, at, any(150, 300), 0, 50, -18); burst(v, at, 4, -20, seed); break;
        default: burst(v, at, 2, -24, seed); ring(v, at, any(2500, 5000), 0, 3, -24);
    }
}
struct Rig {
    Params p;
    std::shared_ptr<VoiceKnobs> c = std::make_shared<VoiceKnobs>();
    VoiceStage stage{p};
    std::unique_ptr<Chain> chain;
    explicit Rig(bool only, bool echoes = false, int speed = 0) {
        p.set(P::lowcut_on, 1); p.set(P::gate_on, 1); p.set(P::voice_only, only); p.set(P::voice_speed, float(speed));
        c->echoes = echoes;
        stage.choose(loads(c));
        chain = std::make_unique<Chain>(p, &stage);                  // now, so that the real voice isn't heard at first
        CHECK(wait_for(stage, VoiceStage::ready));
    }
    Vec feed(const Vec& in) {
        Vec all;
        for (size_t i = 0; i < in.size(); i += 480) {
            const Vec k = left(render(*chain, Vec(in.begin() + long(i), in.begin() + long(std::min(in.size(), i + 480)))).main);
            all.insert(all.end(), k.begin(), k.end());
            stage.settle();
        }
        return all;
    }
};
Vec clatter(Noise what, float room) {
    Vec v = noise(6, room, 5);
    for (int i = 0; i < 6; ++i) add(v, what, 0.5f + 0.8f * float(i), unsigned(10 * i + what));
    return v;
}
// how much quieter the loudest 20 ms that suffers most has become, among those that were clearly heard
float most_lost(const Vec& with, const Vec& without) {
    float worst = 0;
    for (float t = 0; t + 0.02f < float(with.size()) / SR; t += 0.02f)
        if (const float was = level_db(part(without, t, t + 0.02f)); was > -40) worst = std::max(worst, was - level_db(part(with, t, t + 0.02f)));
    return worst;
}
Check* box(View& v) {
    for (auto& c : v.controls()) if (auto* x = dynamic_cast<Check*>(c.get()); x && x->text == "Ignore noises") return x;
    return nullptr;
}
}

TEST(noises_are_not_turned_into_the_new_voice) {
    for (float room : {-60.0f, -46.0f}) for (int k = 0; k < NOISES; ++k) {
        const Vec v = clatter(Noise(k), room);
        const float in = peak(Rig(true).feed(v));
        if (in > 1e-3) std::printf("       noise %d in a room at %.0f dB\n", k, room);
        CHECK_OP(in, <, 1e-3);
        CHECK_OP(peak(part(Rig(false).feed(v), 0.5f, 6)), >, 0.1);              // the noises do get past the gate
    }
}
TEST(fast_typing_stays_silent) {
    Vec v = noise(6, -55, 3);
    for (int i = 0; i < 40; ++i) add(v, i % 3 ? soft_key : i % 2 ? loud_key : low_key, 0.4f + 0.13f * float(i), unsigned(i));
    CHECK_OP(peak(Rig(true).feed(v)), <, 1e-3);
}
TEST(typing_after_singing_goes_silent) {                    // the way in doesn't stay open
    Vec v = join({voice(220, 1), noise(4, -55, 3)});
    for (int i = 0; i < 25; ++i) add(v, i % 2 ? loud_key : soft_key, 1.2f + 0.13f * float(i), unsigned(i));
    CHECK_OP(peak(part(Rig(true).feed(v), 1.6f, 5)), <, 1e-3);
}
TEST(singing_keeps_its_starts_gaps_and_ends) {
    const Vec t = noise(0.03f, -25), s = noise(0.2f, -25, 2), quiet = silence(0.8f);
    for (int speed : {0, 1, 2}) for (float hz : {90.0f, 220.0f, 600.0f}) for (float db : {-12.0f, -30.0f}) {
        const Vec word = voice(hz, 0.5f, db), in = join({quiet, t, word, s, word, s, quiet, word, silence(1)});
        CHECK_OP(most_lost(Rig(true, true, speed).feed(in), Rig(false, true, speed).feed(in)), <, 1);
    }
}
TEST(slowly_fading_and_sliding_words_are_kept) {
    Vec w = voice([](float t) { return 230 - 120 * t; }, 0.7f, -14);
    for (size_t i = 0; i < w.size(); ++i) w[i] *= std::pow(10.0f, -float(i) / SR * 40 / 20);           // 40 dB a second
    const Vec in = join({silence(0.8f), w, silence(0.8f), w, silence(1)});
    CHECK_OP(most_lost(Rig(true, true).feed(in), Rig(false, true).feed(in)), <, 1);
}
TEST(humming_gets_in) {                                      // hardly any overtones, but it holds
    for (float hz : {130.0f, 300.0f}) CHECK_OP(level_db(part(Rig(true).feed(join({silence(0.5f), sine(hz, 2, -20)})), 1, 2.4f)), >, -13);
}
TEST(a_key_just_before_singing_stays_out) {                  // however long the voice takes
    for (int speed : {0, 1, 2}) {
        Vec in = join({silence(1.5f), voice(220, 1), silence(1)});
        add(in, loud_key, 1.2f, 1);
        Rig r(true, true, speed);
        const Vec out = r.feed(in);
        CHECK_OP(peak(part(out, 0, 1.38f + r.stage.delay_ms() / 1000)), <, 1e-3);
        CHECK_OP(peak(out), >, 0.1);
    }
}
TEST(own_voice_and_bypass_dont_ignore_noises) {
    const Vec v = clatter(loud_key, -60);
    Params p, q;
    q.set(P::voice_only, 1);
    CHECK(render(p, v).main == render(q, v).main);
    Rig r(true);
    r.p.set(P::bypass, 1);
    CHECK_OP(peak(part(r.feed(v), 0.5f, 1)), >, 0.05);
}
TEST(ignore_noises_box) {
    AppRig r;
    r.app->set_panel(Panel::voices);
    CHECK(r.app->settings().voice_only && r.engine->params.on(P::voice_only));   // on from the start
    r.app->load_voice("sunny.pth");
    View v(*r.app);
    v.sync();
    Check* c = box(v);
    CHECK(c && c->on && c->enabled);
    if (!c) return;
    v.mouse_down(c->box.x + 5, c->box.y + 11);
    v.mouse_up(c->box.x + 5, c->box.y + 11);
    v.sync();
    CHECK(!c->on && !r.engine->params.on(P::voice_only));
    Settings s;
    s.voice_only = false;
    Temp t;
    save(t.dir, s);
    CHECK(!load(t.dir).voice_only);
    r.app->choose_voice("");
    v.sync();
    CHECK(!c->enabled);                                      // only a new voice needs it
}
