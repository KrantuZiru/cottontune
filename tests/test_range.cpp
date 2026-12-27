// Pitch "Range": the new voice stays between two notes while keeping the ups and downs of the real one.
#include "app/view.h"
#include "dsp/pitch.h"
#include "dsp/range.h"
#include "fake_voice.h"
#include "model_rig.h"
#include <fstream>

static void write(const std::filesystem::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }

namespace {
constexpr float LOW = 52, HIGH = 67;                       // E3 to G4
struct Talk {
    RangeFollower f;
    std::vector<float> in, out;
    explicit Talk(float start = 0) : f(start) {}
    // words around `note`, going up and down 2 keys three times a second, with a pause after each second
    void say(float seconds, float note, float swing = 2) {
        const size_t n = size_t(seconds * SR / 64);
        for (size_t i = 0; i < n; ++i) {
            const float t = float(i) * 64 / SR;
            const bool pause = std::fmod(t, 1.2f) > 1;
            const float m = note + swing * float(std::sin(2 * std::numbers::pi * 3 * t));
            const float s = f.next(pause ? 0 : midi_to_hz(m), 64, LOW, HIGH);
            if (!pause) { in.push_back(m); out.push_back(m + s); }
        }
    }
    static float middle(std::vector<float> v) { std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end()); return v[v.size() / 2]; }
    std::vector<float> last(float seconds) const { return {out.end() - long(seconds * SR / 64), out.end()}; }
};
template <class T> T* find(View& v) { for (auto& c : v.controls()) if (auto* x = dynamic_cast<T*>(c.get()); x && x->visible) return x; return nullptr; }
Drop* mode(View& v) {
    for (auto& c : v.controls()) if (auto* d = dynamic_cast<Drop*>(c.get())) for (auto& i : d->items) if (i.text == "Range") return d;
    return nullptr;
}
}

TEST(range_brings_low_and_high_talkers_into_it) {
    for (float note : {41.0f, 48.0f, 60.0f, 74.0f}) {
        Talk t(12);
        t.say(8, note);
        const auto v = t.last(4);
        CHECK_NEAR(Talk::middle(v), 59.5, 3.5);
        CHECK(*std::min_element(v.begin(), v.end()) > LOW && *std::max_element(v.begin(), v.end()) < HIGH);
    }
}
TEST(range_fits_from_the_first_word) {
    Talk t(0);
    t.say(0.5f, 45);
    CHECK_NEAR(Talk::middle(t.out), 59.5, 4.5);
}
TEST(range_keeps_ups_and_downs) {
    Talk t;
    t.say(8, 48);
    const auto v = t.last(3);
    CHECK_NEAR(*std::max_element(v.begin(), v.end()) - *std::min_element(v.begin(), v.end()), 4, 0.4);
}
TEST(range_follows_a_voice_that_goes_up_and_does_it_gently) {
    Talk t;
    t.say(8, 48);
    const float low = t.f.shift();
    float before = low, most = 0;
    for (int i = 0; i < 100; ++i) { t.say(0.1f, 60, 0); most = std::max(most, std::abs(t.f.shift() - before)); before = t.f.shift(); }
    CHECK_OP(t.f.shift(), <, low - 5);                     // an octave up isn't lifted as much
    CHECK_OP(most, <, 1);                                  // no more than one key in a tenth of a second
    t.say(10, 60);
    CHECK(Talk::middle(t.last(3)) < HIGH - 3);
}
TEST(range_lets_excitement_through) {                      // two keys up for a while is a mood, not another voice
    Talk t;
    t.say(8, 48);
    const float calm = Talk::middle(t.last(4));
    t.say(8, 50);
    CHECK_OP(Talk::middle(t.last(4)), >, calm + 1.5f);
}
TEST(range_eases_shouts_back) {
    Talk t;
    t.say(8, 48);
    const float s = t.f.next(midi_to_hz(68), 64, LOW, HIGH);
    CHECK(68 + s > HIGH && 68 + s < HIGH + 5);
}
TEST(range_waits_through_silence) {
    Talk t;
    t.say(5, 48);
    const float s = t.f.shift();
    for (int i = 0; i < 20000; ++i) t.f.next(0, 64, LOW, HIGH);
    CHECK_NEAR(t.f.shift(), s, 0.01);
}
TEST(range_reaches_the_voice_model) {
    Params p;
    p.set(P::voice_pitch, 24); p.set(P::voice_range, 1); p.set(P::voice_low, LOW); p.set(P::voice_high, HIGH);
    const auto c = std::make_shared<VoiceKnobs>();
    VoiceStage s{p};
    s.choose(loads(c));
    CHECK(wait_for(s, VoiceStage::ready));
    Chain chain(p, &s);
    const auto sing = [&](float hz) {
        const Vec v = voice(hz, 6);
        for (size_t i = 0; i < v.size(); i += 480) { render(chain, Vec(v.begin() + long(i), v.begin() + long(i + 480))); s.settle(); }
        return hz_to_midi(c->last_hz);
    };
    CHECK_NEAR(sing(110), 59.5, 3);
    CHECK_NEAR(45 + chain.voice_shift(), hz_to_midi(c->last_hz), 0.2);
    CHECK_NEAR(hz_to_midi(chain.tuned_hz()), hz_to_midi(c->last_hz), 0.1);
    p.set(P::tune_on, 1); p.set(P::tune_ms, 0); p.set(P::tune_amount, 1);        // autotune aims for notes after the move
    const float tuned = sing(113);
    CHECK_NEAR(tuned, std::round(tuned), 0.05);
    p.set(P::tune_on, 0); p.set(P::voice_range, 0);
    CHECK_NEAR(sing(110), 69, 0.1);                        // Fixed is as before
    CHECK_NEAR(chain.voice_shift(), 24, 0.01);
}
TEST(range_is_kept_for_each_voice) {
    Temp t;
    Settings s;
    s.voices = {{"a.pth", "a", 3}, {"b.pth", "b", -5, true, 40, 60}};
    save(t.dir, s);
    CHECK(load(t.dir) == s);
    CHECK(!s.voices[0].range && s.voices[0].low < s.voices[0].high);
    write(t.dir / "settings.ini", "Krantu Voice settings\nvoice_file=9|c.pth|c\nvoice_file=1|d.pth|d|1|60|61\nvoice_file=1|e.pth|e|1|50|62\n");
    const Settings old = load(t.dir);
    CHECK(old.voices.size() == 2 && old.voices[0].pitch == 9 && !old.voices[0].range);       // as the last version wrote it
    CHECK(old.voices[1].range && old.voices[1].low == 50 && old.voices[1].high == 62);
}
TEST(range_slider_in_the_window) {
    AppRig r;
    r.app->set_panel(Panel::voices);
    r.app->load_voice("sunny.pth");
    View v(*r.app);
    v.sync();
    Drop* d = mode(v);
    CHECK(d && d->enabled && d->id == "0" && !find<RangeSlider>(v));             // Fixed until chosen
    if (!d) return;
    d->choose("1");
    v.sync();
    RangeSlider* s = find<RangeSlider>(v);
    CHECK(s && s->enabled && r.engine->params.on(P::voice_range));
    if (!s) return;
    const float low = s->low, high = s->high;
    v.mouse_down(s->x_of(high), s->box.y + 14);
    v.mouse_move(s->x_of(high + 5), s->box.y + 14);
    v.mouse_up(s->x_of(high + 5), s->box.y + 14);
    v.sync();
    CHECK_NEAR(s->high, high + 5, 1);
    CHECK(s->low == low && r.engine->params.get(P::voice_high) == s->high && r.app->settings().voices[0].high == int(s->high));
    v.mouse_down(s->x_of(low), s->box.y + 14);             // the two handles never cross
    v.mouse_move(s->x_of(s->max), s->box.y + 14);
    v.mouse_up(s->x_of(s->max), s->box.y + 14);
    v.sync();
    CHECK(s->high - s->low >= RangeSlider::LEAST && r.engine->params.get(P::voice_low) == s->low);
    CHECK(s->now.empty());
    r.app->set_on(true);
    r.run(1);
    v.sync();
    CHECK(s->now.starts_with("now "));
    r.app->choose_voice("");
    v.sync();
    CHECK(!mode(v)->enabled);
}
TEST(range_slider_with_the_keyboard) {
    RangeSlider s;
    s.box = {0, 0, 400, 28};
    s.min = 36; s.max = 84; s.low = 52; s.high = 67;
    int changes = 0;
    s.change = [&](float, float) { ++changes; };
    s.key(VK_RIGHT);
    CHECK(s.low == 53 && s.high == 67);
    s.key(VK_SPACE);                                       // the other handle
    s.key(VK_LEFT);
    CHECK(s.low == 53 && s.high == 66 && changes == 2);
    s.key(VK_HOME);
    CHECK(s.low == s.home_low && s.high == s.home_high);
}
