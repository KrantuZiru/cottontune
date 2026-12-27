// Word ends: hearing the pitch until the voice really stops, and letting the model hear what comes next.
#include "check.h"
#include "signals.h"
#include "dsp/chain.h"
#include "dsp/judge.h"
#include "app/store.h"
#include "app/view.h"
#include "fake_voice.h"
#include "model_rig.h"
#include "temp.h"

namespace {
struct Heard { Vec live, judged; };
Heard hear(const Vec& x) {
    const int steps = int(x.size() / 480);
    Heard h{Vec(size_t(steps)), Vec(size_t(steps))};
    PitchDetector d;
    for (int i = 0; i < steps; ++i) h.live[size_t(i)] = d.process(&x[size_t(i * 480)], 480);
    judge(x.data(), steps, h.live.data(), 0, h.judged.data());
    return h;
}
// A note of 0.5 s that dies away to a thousandth in `ms`, then silence
Vec dying(float hz, float ms) {
    Vec v = voice(hz, 0.5f + ms / 1000);
    for (size_t i = 24000; i < v.size(); ++i) v[i] *= std::pow(10.0f, -3 * float(i - 24000) / (ms * 48));
    return join({v, silence(0.3f)});
}
int last_heard(const Vec& hz, int late) { int k = int(hz.size()) - 1; while (k > 0 && hz[size_t(k)] <= 0) --k; return (k - late) * 10; }
struct Stage {
    Params p;
    std::shared_ptr<VoiceKnobs> c = std::make_shared<VoiceKnobs>();
    VoiceStage stage{p};
    Chain chain{p, &stage};
    Stage(int speed, bool smooth) { p.set(P::voice_speed, float(speed)); p.set(P::voice_smooth, smooth); }
    void choose() { stage.choose(loads(c)); CHECK(wait_for(stage, VoiceStage::ready)); }
    Vec feed(const Vec& in) {
        Vec o;
        for (size_t i = 0; i + 480 <= in.size(); i += 480) {
            const Vec k = left(render(chain, Vec(in.begin() + long(i), in.begin() + long(i + 480))).main);
            o.insert(o.end(), k.begin(), k.end());
            stage.settle();
        }
        return o;
    }
};
}

TEST(a_note_is_heard_until_it_ends) {
    for (const float hz : {110.0f, 160.0f, 220.0f, 330.0f}) for (const float ms : {60.0f, 120.0f}) {
        const Heard h = hear(dying(hz, ms));
        CHECK_OP(last_heard(h.judged, 0), >=, last_heard(h.live, 2) + 10);
        CHECK_OP(last_heard(h.judged, 0), <=, 500 + ms + 20);
        for (int i = 5; i < last_heard(h.judged, 0) / 10; ++i) CHECK_NEAR(h.judged[size_t(i)] / hz, 1, 0.03);
    }
}
TEST(no_pitch_is_made_up) {
    for (const Vec& x : {noise(1, -20, 5), silence(1), noise(1, -55, 6)}) {
        int n = 0;
        for (const float hz : hear(x).judged) n += hz > 0;
        CHECK_OP(n, <=, 2);
    }
}
TEST(a_misheard_octave_is_put_right) {
    const Vec x = voice(200, 0.6f);
    Heard h = hear(x);
    for (int i = 30; i < 34; ++i) h.live[size_t(i)] = 100;
    judge(x.data(), 60, h.live.data(), 0, h.judged.data());
    for (int i = 10; i < 50; ++i) CHECK_NEAR(h.judged[size_t(i)], 200, 4);
}
// Rough singing: from `from` to `to` ms every other period is weaker, which sounds an octave lower
Vec rough(float hz, float seconds, float from, float to) {
    Vec v = voice(hz, seconds);
    for (size_t i = size_t(from * 48); i < size_t(to * 48) && i < v.size(); ++i) if (int(float(i) * hz / 48000) % 2) v[i] *= 0.45f;
    return v;
}
TEST(a_rough_moment_keeps_its_octave) {
    for (const float hz : {220.0f, 268.0f, 330.0f}) {
        const Vec start = join({silence(0.2f), rough(hz, 0.6f, 0, 60)}), middle = rough(hz, 0.8f, 400, 450);
        int low = 0;                                         // otherwise this shows nothing
        for (const Vec* x : {&start, &middle}) {
            const Heard h = hear(*x);
            for (const float f : h.live) low += f > 0 && f < hz * 0.6f;
            for (const float f : h.judged) CHECK(f <= 0 || std::abs(f / hz - 1) < 0.06f);
        }
        CHECK_OP(low, >=, 4);
    }
}
TEST(a_sung_octave_leap_stays) {
    for (const auto& [a, b] : {std::pair{200.0f, 400.0f}, std::pair{400.0f, 200.0f}}) {
        const Heard h = hear(join({voice(a, 0.3f), voice(b, 0.15f), voice(a, 0.3f)}));
        for (int i = 6; i < 26; ++i) CHECK_NEAR(h.judged[size_t(i)] / a, 1, 0.04);
        for (int i = 34; i < 41; ++i) CHECK_NEAR(h.judged[size_t(i)] / b, 1, 0.04);
    }
}
TEST(what_was_judged_before_is_left_alone) {
    const Vec x = voice(200, 0.6f);
    Heard h = hear(x);
    for (int i = 0; i < 6; ++i) h.judged[size_t(i)] = 100;
    judge(x.data(), 60, h.live.data(), 6, h.judged.data());
    for (int i = 0; i < 6; ++i) CHECK(h.judged[size_t(i)] == 100);
    CHECK_NEAR(h.judged[20], 200, 4);
}
TEST(the_model_gets_the_judged_pitch) {
    Stage r(1, true);
    r.c->step_ms = 160;
    r.choose();
    r.feed(join({voice(220, 1), dying(160, 100), silence(0.2f)}));
    Vec all;
    { std::lock_guard g(r.c->lock); all = r.c->pitches; }
    float longest = 0;                                       // the note may not end sooner than the judge says
    for (const float hz : all) longest += hz > 150 && hz < 170 ? 10.0f : 0.0f;
    const Heard h = hear(join({voice(220, 1), dying(160, 100), silence(0.2f)}));
    float judged = 0;
    for (const float hz : h.judged) judged += hz > 150 && hz < 170 ? 10.0f : 0.0f;
    CHECK_NEAR(longest, judged, 10);
}
TEST(autotune_still_decides_the_note) {
    Stage r(0, false);
    r.p.set(P::tune_on, 1); r.p.set(P::tune_amount, 1); r.p.set(P::tune_ms, 0); r.p.set(P::voice_pitch, 12);
    r.choose();
    r.feed(voice(226, 1.6f));
    CHECK_NEAR(r.c->last_hz, 440, 1);
    CHECK_NEAR(r.c->middle_hz, 440, 1);
}
TEST(smoother_words_hear_further_ahead) {
    const int model[] = {160, 320, 320};
    for (const int speed : {0, 1, 2}) {
        Stage plain(speed, false), r(speed, true);
        plain.choose();
        r.c->echoes = true;
        r.choose();
        CHECK(r.c->chunk_ms == model[speed]);
        const Vec in = join({noise(2.013f, -20, 3), noise(0.5f, -20, 4)});
        const Vec v = r.feed(join({in, silence(0.7f)}));
        double best = -1;
        int at = 0;
        for (int lag = 0; lag < 28800; ++lag) {
            double s = 0;
            for (int i = 48000; i < 48000 + 9600; i += 7) s += double(in[size_t(i)]) * v[size_t(i + lag)];
            if (s > best) { best = s; at = lag; }
        }
        CHECK_NEAR(at / 48.0, r.chain.delay_ms(), 2);
        plain.feed(silence(0.5f));
        CHECK_OP(r.chain.delay_ms(), <=, plain.chain.delay_ms() + (speed == 2 ? 5 : 66));
        CHECK_OP(r.chain.delay_ms(), >=, plain.chain.delay_ms() - 90);
        CHECK(r.stage.late_chunks() == 0);
    }
}
TEST(smoother_words_can_change_while_singing) {
    Stage r(1, false);
    r.choose();
    r.feed(sine(220, 1, -12));
    r.p.set(P::voice_smooth, 1);
    CHECK(soon([&] { return r.c->loads == 2; }));
    CHECK(wait_for(r.stage, VoiceStage::ready));
    r.feed(sine(220, 1, -12));
    CHECK_NEAR(pitch_hz(r.feed(sine(220, 1, -12))), 500, 0.5);
}
TEST(smoother_words_box) {
    AppRig r;
    r.app->set_panel(Panel::voices);
    r.app->load_voice(r.pth("sunny.pth"));
    CHECK(r.ready());
    View v(*r.app);
    v.sync();
    Check* c = nullptr;
    for (auto& x : v.controls()) if (auto* k = dynamic_cast<Check*>(x.get()); k && k->text == "Smoother words") c = k;
    CHECK(c && c->visible && c->enabled && !c->on);          // costs delay, so it is a choice
    if (!c) return;
    v.mouse_down(c->box.x + 5, c->box.y + 11);
    v.mouse_up(c->box.x + 5, c->box.y + 11);
    v.sync();
    CHECK(c->on && r.engine->params.on(P::voice_smooth));
    Settings s;
    s.voice_smooth = true;
    Temp t;
    save(t.dir, s);
    CHECK(load(t.dir).voice_smooth && !Settings{}.voice_smooth);
    r.app->load_voice("gone.pth");
    CHECK(wait_for(r.engine->voice(), VoiceStage::failed));
    v.sync();
    CHECK(c->visible);                                       // the reason has lines of its own
    r.app->choose_voice("");
    v.sync();
    CHECK(!c->enabled);
}
