// Small things that make it nicer to use.
#include <cstring>
#include "app/chime.h"
#include "app/view.h"
#include "model_rig.h"

template <class T> static T* named(View& v, const std::string& text) {
    for (auto& c : v.controls()) if (auto* x = dynamic_cast<T*>(c.get()); x && x->visible && x->text == text) return x;
    return nullptr;
}
static void press(View& v, const Control* c) {
    v.mouse_down(c->box.x + 5, c->box.y + c->box.h / 2);
    v.mouse_up(c->box.x + 5, c->box.y + c->box.h / 2);
    v.sync();
}

TEST(place_and_choices_survive_relaunch) {
    AppRig r;
    CHECK(!r.app->settings().placed && !r.app->settings().on_top && !r.app->settings().shortcuts);
    r.app->set_place(3900, -20);
    r.app->set_on_top(true);
    r.app->set_shortcuts(true);
    r.relaunch();
    const Settings& s = r.app->settings();
    CHECK(s.placed && s.x == 3900 && s.y == -20 && s.on_top && s.shortcuts);
}

TEST(the_window_has_both_choices) {
    AppRig r;
    r.app->set_panel(Panel::setup);
    View v(*r.app);
    for (int columns : {1, 2}) {
        v.arrange(columns == 1 ? View::WIDTH : View::WIDE, columns);
        for (const char* text : {"Always on top", "Shortcut keys"}) {
            auto* c = named<Check>(v, text);
            CHECK(c);
            if (!c) return;
            const bool was = c->on;
            press(v, c);
            CHECK(c->on == !was);
        }
    }
    CHECK(!r.app->settings().on_top && !r.app->settings().shortcuts);
}

TEST(title_says_when_you_are_not_heard_as_usual) {
    AppRig r;
    CHECK(r.app->title() == "Cottontone");
    r.app->set_bypass(true);
    CHECK(r.app->title() == "Real voice - Cottontone");
    r.app->set_mute(true);
    CHECK(r.app->title() == "Muted - Cottontone");
    r.app->set_mute(false);
    r.app->set_bypass(false);
    CHECK(r.app->title() == "Cottontone");
}

TEST(singing_while_muted_is_pointed_out) {
    AppRig r;
    r.app->set_on(true);
    r.run(1);
    r.app->set_mute(true);
    r.run(0.3);
    CHECK(r.app->warning().empty());                       // you may still be finishing a word
    r.run(3);
    CHECK(r.says("You're muted"));
    r.app->set_mute(false);
    r.run(0.1);
    CHECK(r.app->warning().empty());
}
TEST(a_quiet_room_while_muted_is_fine) {
    AppRig r;
    r.fake->feed("mic", noise(1, -55));
    r.app->set_on(true);
    r.app->set_mute(true);
    r.run(5);
    CHECK(r.app->warning().empty());
}

TEST(a_silent_mic_is_pointed_out) {
    AppRig r;
    r.fake->feed("mic", join({sine(440, 2, -20), silence(14), sine(440, 6, -20)}));
    r.app->set_on(true);
    r.run(8);
    CHECK(r.app->warning().empty());
    r.run(6.5);
    CHECK(r.says("No sound from Acme Mic"));
    r.run(3);
    CHECK(r.app->warning().empty());                       // it is back
}
TEST(no_warnings_while_off) {
    AppRig r;
    r.fake->feed("mic", silence(1));
    r.run(15);
    CHECK(r.app->warning().empty());
}

TEST(a_taken_shortcut_is_named) {
    AppRig r;
    r.app->refuse_shortcut("Ctrl+Alt+M");
    CHECK(r.says("Ctrl+Alt+M") && r.app->urgent());
}

TEST(chime_is_a_short_quiet_wav) {
    const auto w = chime(660, 880);
    CHECK_OP(w.size(), >, 44);
    if (w.size() <= 44) return;
    CHECK(!std::memcmp(w.data(), "RIFF", 4) && !std::memcmp(w.data() + 8, "WAVEfmt ", 8) && !std::memcmp(w.data() + 36, "data", 4));
    uint32_t riff, data;
    std::memcpy(&riff, w.data() + 4, 4);
    std::memcpy(&data, w.data() + 40, 4);
    CHECK(riff == w.size() - 8 && data == w.size() - 44);
    Vec v(data / 2);
    for (size_t i = 0; i < v.size(); ++i) { int16_t s; std::memcpy(&s, w.data() + 44 + 2 * i, 2); v[i] = float(s) / 32768; }
    CHECK_OP(float(v.size()) / SR, <, 0.4f);
    CHECK_OP(peak(v), <, 0.15f);
    CHECK_OP(peak(v), >, 0.03f);
    CHECK_OP(max_step(v), <, 0.03f);                       // no clicks
    CHECK_NEAR(pitch_hz(part(v, 0.01f, 0.08f)), 660, 15);
}
