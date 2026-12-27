// The Voice row: loading, choosing and removing voices. The mic sings 440 Hz and the new voice 500 Hz.
#include "app/help.h"
#include "app/view.h"
#include "model_rig.h"

namespace {
template <class T> T* find(View& v, const std::string& text) {
    for (auto& c : v.controls()) if (auto* x = dynamic_cast<T*>(c.get()); x && x->text == text && x->visible) return x;
    return nullptr;
}
Drop* drop_with(View& v, const std::string& item) {
    for (auto& c : v.controls()) if (auto* d = dynamic_cast<Drop*>(c.get())) for (auto& i : d->items) if (i.text == item) return d;
    return nullptr;
}
bool shows(View& v, const std::string& text) {
    v.sync();
    for (auto& c : v.controls()) if (auto* l = dynamic_cast<Label*>(c.get()); l && l->visible && l->text.find(text) != std::string::npos) return true;
    return false;
}
void click(View& v, const std::string& text) {
    v.sync();
    Button* b = find<Button>(v, text);
    CHECK(b != nullptr);
    if (!b) return;
    v.mouse_down(b->box.x + 8, b->box.y + 8);
    v.mouse_up(b->box.x + 8, b->box.y + 8);
    v.sync();
}
float real_voice(const Vec& v) { return band_db(v, 430, 450); }
bool failed(AppRig& r) { return wait_for(r.engine->voice(), VoiceStage::failed); }
}

TEST(voice_is_off_by_default) {
    AppRig r;
    CHECK(r.app->settings().voice.empty() && r.app->settings().voices.empty() && r.app->settings().voice_speed == 0);
    CHECK(!r.engine->voice().chosen() && r.knobs->loads == 0);
    View v(*r.app);
    Drop* d = drop_with(v, "My own voice");
    CHECK(d && d->id.empty() && d->items.size() == 1);
    click(v, "Voices");
    CHECK(shows(v, "Load voice"));
}
TEST(loaded_voice_is_remembered) {
    AppRig r;
    const auto file = r.pth("S\xC3\xA4nger 1.pth");
    r.app->load_voice(file);
    CHECK(r.ready());
    CHECK(r.app->settings().voices.size() == 1 && r.app->settings().voices[0].name == "S\xC3\xA4nger 1");
    r.app->set_on(true);
    r.sing(0.5);
    r.cable();
    r.sing(1);
    const Vec v = r.cable();
    CHECK_NEAR(pitch_hz(v), 500, 1);
    CHECK_OP(real_voice(v), <, -60);

    r.app->load_voice(file);                                            // again: still in the list only once
    CHECK(r.app->settings().voices.size() == 1);
    r.relaunch();
    CHECK(r.engine->voice().chosen() && r.ready());
    CHECK(r.app->settings().voice == r.app->settings().voices.at(0).path);
    r.app->choose_voice("");
    r.relaunch();
    CHECK(!r.engine->voice().chosen() && r.app->settings().voices.size() == 1);
}
TEST(pitch_is_per_voice) {
    AppRig r;
    auto& p = r.engine->params;
    r.app->load_voice(r.pth("a.pth"));
    r.app->set_voice_pitch(12);
    r.app->load_voice(r.pth("b.pth"));
    CHECK(p.get(P::voice_pitch) == 0);
    r.app->set_voice_pitch(-99);
    CHECK(p.get(P::voice_pitch) == -24);
    const auto voices = r.app->settings().voices;
    CHECK(voices.size() == 2);
    r.app->choose_voice(voices.at(0).path);
    CHECK(p.get(P::voice_pitch) == 12);
    r.app->choose_voice("");
    CHECK(p.get(P::voice_pitch) == 0);
    r.app->set_voice_pitch(5);                                          // no voice, so there is nothing to set
    r.app->choose_voice(voices.at(1).path);
    r.relaunch();
    CHECK(r.engine->params.get(P::voice_pitch) == -24);
    CHECK(r.app->settings().voices.at(0).pitch == 12);
}
TEST(speed_is_remembered) {
    AppRig r;
    r.app->load_voice(r.pth("a.pth"));
    CHECK(r.ready() && r.knobs->chunk_ms == 80);
    r.app->set_voice_speed(1);
    CHECK(soon([&] { return r.knobs->chunk_ms == 160; }));
    r.relaunch();
    CHECK(r.ready() && r.knobs->chunk_ms == 160);
    r.app->set_voice_speed(9);
    CHECK(r.app->settings().voice_speed == 2);
}
TEST(changing_the_sound_leaves_the_voice_alone) {
    AppRig r;
    r.app->load_voice(r.pth("a.pth"));
    r.app->set_voice_pitch(7);
    r.app->set_voice_speed(1);
    r.app->choose_sound("Dreamy");
    r.app->set_space(80);
    r.app->set_key(4, true);
    CHECK(r.engine->params.get(P::voice_pitch) == 7 && r.engine->params.get(P::voice_speed) == 1);
    CHECK(r.app->save_sound("Mine") && !r.app->settings().mine.at("Mine").extra.contains(P::voice_pitch));
}
TEST(loading_never_holds_up_the_window) {
    AppRig r;
    r.knobs->stuck = true;
    r.app->set_panel(Panel::voices);
    View v(*r.app);
    r.app->load_voice(r.pth("a.pth"));
    const auto start = std::chrono::steady_clock::now();
    r.app->tick();
    CHECK(shows(v, "Loading voice..."));
    CHECK(std::chrono::steady_clock::now() - start < 500ms);
    r.knobs->stuck = false;
    CHECK(r.ready());
    CHECK(!shows(v, "Loading voice..."));
}
TEST(nothing_is_heard_until_a_remembered_voice_is_ready) {
    AppRig r;
    r.app->load_voice(r.pth("a.pth"));
    CHECK(r.ready());
    r.app->set_on(true);
    r.knobs->stuck = true;
    r.relaunch();                                                       // comes up switched on, with the voice still loading
    r.run(1);
    CHECK(peak(r.cable()) == 0);
    r.knobs->stuck = false;
    CHECK(r.ready());
    r.sing(1);
    CHECK_OP(real_voice(r.cable()), <, -60);
}
TEST(missing_file_stays_silent_and_says_so) {
    AppRig r;
    const auto file = r.pth("a.pth");
    r.app->load_voice(file);
    CHECK(r.ready());
    r.app->set_on(true);
    std::filesystem::remove(file);
    r.relaunch();
    CHECK(failed(r));
    r.run(1);
    CHECK(peak(r.cable()) == 0);
    r.app->set_panel(Panel::voices);
    View v(*r.app);
    CHECK(shows(v, "Is its drive plugged in?"));
    CHECK(shows(v, "Others hear silence"));
    CHECK(r.app->settings().voices.size() == 1);
    r.pth("a.pth");                                                     // the drive is back
    r.app->choose_voice(r.app->settings().voice);                       // picking it again tries again
    CHECK(r.ready());
}
TEST(failed_voice_stays_silent_until_off) {
    AppRig r;
    r.app->load_voice(r.pth("a.pth"));
    CHECK(r.ready());
    r.app->set_on(true);
    r.sing(0.5);
    r.knobs->breaks = true;
    r.sing(0.5);
    CHECK(failed(r));
    r.cable();
    r.app->choose_sound("Natural");
    r.sing(2.5);
    const Vec v1 = r.cable();                                           // only the new voice's reverb, dying away
    CHECK_OP(real_voice(part(v1, 0, 0.5f)), <, -90);
    CHECK_OP(level_db(part(v1, 2, 2.5f)), <, -120);
    r.app->set_panel(Panel::voices);
    View v(*r.app);
    CHECK(shows(v, "the card went away"));
    r.app->choose_voice("");
    r.sing(0.5);
    CHECK_NEAR(pitch_hz(r.tail("cable", 0.3f)), 440, 1);
}
TEST(picking_the_working_voice_again_keeps_it_playing) {
    AppRig r;
    r.app->load_voice(r.pth("a.pth"));
    CHECK(r.ready());
    r.app->choose_voice(r.app->settings().voice);
    CHECK(r.engine->voice().state() == VoiceStage::ready && r.knobs->loads == 1);
    r.app->choose_voice("no such voice");
    CHECK(r.engine->voice().state() == VoiceStage::ready && !r.app->settings().voice.empty());
}
TEST(opens_with_bypass_off_when_voice_chosen) {
    AppRig r;
    r.app->load_voice(r.pth("a.pth"));
    r.app->set_bypass(true);
    r.relaunch();
    CHECK(!r.app->settings().bypass && !r.engine->params.on(P::bypass));
    r.app->choose_voice("");
    r.app->set_bypass(true);
    r.relaunch();
    CHECK(r.app->settings().bypass && r.engine->params.on(P::bypass));
}
TEST(my_real_voice_says_what_others_hear) {
    AppRig r;
    r.app->set_panel(Panel::voices);
    View v(*r.app);
    r.app->load_voice(r.pth("a.pth"));
    r.app->set_on(true);
    r.app->set_bypass(true);
    r.run(0.1);
    v.mouse_leave();
    CHECK(shows(v, "Others hear your real voice"));
    CHECK(r.ready() && !shows(v, "instead of your own"));
    r.app->choose_voice("");
    CHECK(shows(v, "Others hear your plain voice"));
}
TEST(no_voice_folder_disables_voice_with_reason) {
    AppRig r;
    r.app->load_voice(r.pth("a.pth"));
    CHECK(r.ready());
    r.app->choose_voice("");
    std::filesystem::remove_all(r.voice_folder);
    r.app->set_panel(Panel::voices);
    r.relaunch();
    View v(*r.app);
    CHECK(!find<Button>(v, "Load voice...")->enabled && !drop_with(v, "My own voice")->enabled && !drop_with(v, "Quick")->enabled);
    CHECK(shows(v, "\"voice\" folder"));
    const auto one = r.app->settings().voices.at(0).path;
    r.app->choose_voice(one);
    CHECK(r.app->settings().voice.empty());
}
TEST(voice_folder_gone_while_a_voice_is_chosen_can_still_be_switched_off) {
    AppRig r;
    r.app->load_voice(r.pth("a.pth"));
    CHECK(r.ready());
    r.app->set_on(true);
    std::filesystem::remove_all(r.voice_folder);
    r.app->set_panel(Panel::voices);
    r.relaunch();
    r.run(0.5);
    CHECK(peak(r.cable()) == 0);
    View v(*r.app);
    Drop* d = drop_with(v, "My own voice");
    CHECK(d->enabled && shows(v, "\"voice\" folder"));
    d->choose("");
    r.run(0.5);
    CHECK_NEAR(pitch_hz(r.tail("cable", 0.3f)), 440, 1);
}
TEST(removing_a_voice_keeps_the_file) {
    AppRig r;
    const auto a = r.pth("a.pth"), b = r.pth("b.pth");
    r.app->load_voice(a);
    r.app->load_voice(b);
    r.app->set_panel(Panel::voices);
    View v(*r.app);
    click(v, "Remove");
    CHECK(r.app->settings().voices.size() == 2);                        // asks once more
    click(v, "Really?");
    CHECK(r.app->settings().voices.size() == 1 && r.app->settings().voices[0].name == "a");
    CHECK(r.app->settings().voice.empty() && !r.engine->voice().chosen());
    CHECK(std::filesystem::exists(b));
    CHECK(!find<Button>(v, "Remove")->enabled);                         // nothing is chosen now
}
TEST(voice_row_drives_the_app) {
    AppRig r;
    r.app->set_panel(Panel::voices);
    View v(*r.app);
    int asked = 0;
    v.pick_voice = [&] { ++asked; };
    click(v, "Load voice...");
    CHECK(asked == 1);
    CHECK(!find<Slider>(v, "Pitch")->enabled);
    r.app->load_voice(r.pth("a.pth"));
    v.sync();
    Slider* s = find<Slider>(v, "Pitch");
    CHECK(s->enabled && s->min == -24 && s->max == 24);
    s->key(VK_RIGHT);
    CHECK(r.engine->params.get(P::voice_pitch) == 1 && s->show(1) == "+1" && s->show(-3) == "-3" && s->show(0) == "0");
    Drop* speed = drop_with(v, "Balanced");
    CHECK(speed && speed->id == "0" && speed->items.size() == 3);
    speed->choose("1");
    CHECK(r.app->settings().voice_speed == 1);
    drop_with(v, "My own voice")->choose("");
    CHECK(r.app->settings().voice.empty());
}
TEST(long_reasons_stay_short_enough_to_read) {
    AppRig r;
    for (int i = 0; i < 200; ++i) r.knobs->refuse += "\xC3\xA4";
    r.app->load_voice(r.pth("a.pth"));
    CHECK(failed(r));
    const std::string t = r.app->voice_text();
    CHECK(t.size() > 100 && t.size() <= 210 && t.ends_with("..."));
    CHECK((static_cast<unsigned char>(t[t.size() - 4]) & 0xC0) == 0x80 && t.size() % 2 == std::string("Not working: ...").size() % 2);   // no letter cut in half
}
TEST(help_explains_voices) {
    const std::string h = help_text();
    for (const char* w : {"CHANGING YOUR VOICE", ".pth", "Quick", "Balanced", "Steady", "+12", "-12", "MY REAL VOICE"}) CHECK(h.find(w) != std::string::npos);
}
