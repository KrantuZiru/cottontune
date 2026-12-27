#include "app/effects.h"
#include "app/help.h"
#include "app/sounds.h"
#include "app/view.h"
#include "model_rig.h"

namespace {
template <class T> T* find(View& v, const std::string& text) {
    for (auto& c : v.controls()) if (auto* x = dynamic_cast<T*>(c.get()); x && x->text == text && x->visible) return x;
    return nullptr;
}
void click(View& v, const std::string& text) {
    v.sync();
    Control* c = find<Button>(v, text);
    if (!c) c = find<Check>(v, text);
    CHECK(c != nullptr);
    if (!c) return;
    const int x = c->box.x + 8, y = c->box.y + c->box.h / 2;
    v.mouse_down(x, y);
    v.mouse_up(x, y);
    v.sync();
}
void type(View& v, const std::wstring& s) { for (wchar_t c : s) v.type(c); v.sync(); }
}

TEST(sound_choice_sets_engine) {
    AppRig r;
    auto& p = r.engine->params;
    CHECK_NEAR(p.get(P::comp_amount), 0.48, 1e-4);           // Polished from the start
    r.app->choose_sound("Dreamy");
    CHECK(p.get(P::echo_ms) == 380 && p.on(P::echo_on));
    r.app->choose_sound("Natural");
    CHECK(!p.on(P::echo_on) && !p.on(P::tune_on) && !p.on(P::layers_on));
    r.app->set_polish(100);
    CHECK_NEAR(p.get(P::comp_amount), 0.8, 1e-4);
    r.app->set_space(0);
    CHECK(!p.on(P::reverb_on));
    r.relaunch();
    CHECK(r.app->settings().sound == "Natural");
    CHECK_NEAR(r.engine->params.get(P::comp_amount), 0.8, 1e-4);
}
TEST(edited_label_appears_and_clears) {
    AppRig r;
    View v(*r.app);
    CHECK(!find<Label>(v, "Now: Polished (edited)") && !find<Button>(v, "Save as..."));
    r.app->edit(P::eq_low, 3);
    v.sync();
    CHECK(find<Label>(v, "Now: Polished (edited)"));
    click(v, "Polished");
    CHECK(!find<Label>(v, "Now: Polished (edited)") && !r.app->edited());
    CHECK_NEAR(r.engine->params.get(P::eq_low), -1.2, 1e-4);
}
TEST(every_effect_has_switch_and_sliders) {
    const auto& g = effect_groups();
    const char* order[] = {"Low-cut and noise gate", "Autotune", "EQ", "Compressor", "De-esser", "Warmth", "Layers", "Echo", "Reverb", "Deeper / higher", "Robot", "Phone line", "Wobble", "Output gate", "Limiter"};
    CHECK(g.size() == 15);
    std::vector<P> seen;
    for (size_t i = 0; i < g.size() && i < 15; ++i) {
        CHECK(std::string(g[i].title) == order[i]);
        for (auto& row : g[i].rows) {
            CHECK(row.on.has_value() == (i != 14));
            if (row.on) { seen.push_back(*row.on); CHECK(!row.knobs.empty()); }
            for (auto& k : row.knobs) seen.push_back(k.p);
        }
    }
    for (int i = int(P::lowcut_on); i < int(P::voice_pitch); ++i)      // the voice has its own row
        if (P(i) != P::key_root && P(i) != P::key_minor) CHECK(std::count(seen.begin(), seen.end(), P(i)) == 1);

    AppRig r;
    View v(*r.app);
    CHECK(!find<Check>(v, "Compressor"));
    click(v, "Adjust");
    CHECK(r.app->settings().panel == Panel::adjust);
    click(v, "Clean-up");
    click(v, "Compressor");
    CHECK(!r.engine->params.on(P::comp_on) && r.app->edited());
    Slider* s = find<Slider>(v, "Middle");
    CHECK(s != nullptr);
    if (s) { s->key(VK_RIGHT); CHECK(r.engine->params.get(P::eq_mid) > -2.4f); }
    r.relaunch();
    CHECK(r.app->settings().panel == Panel::clean && !r.engine->params.on(P::comp_on));
}
TEST(key_choice_updates_engine) {
    AppRig r;
    r.app->choose_sound("Big chorus");
    CHECK(r.engine->params.get(P::harm_up) == 0);
    CHECK(r.app->note().find("key") != std::string::npos);
    r.app->set_key(9, true);
    CHECK(r.engine->params.get(P::key_root) == 9 && r.engine->params.on(P::key_minor));
    CHECK_NEAR(r.engine->params.get(P::harm_up), 0.4, 1e-4);
    CHECK(r.app->note().empty());
    r.relaunch();
    CHECK(r.engine->params.get(P::key_root) == 9);
}
TEST(save_rename_delete_sound) {
    AppRig r;
    View v(*r.app);
    r.app->edit(P::echo_on, 1);
    click(v, "Save as...");
    type(v, L" Caf\x00e9x");
    v.key(VK_BACK, false);
    type(v, L"\b");                                          // the same key press also arrives as a character
    type(v, L" 1");
    v.key(VK_RETURN, false);
    v.sync();
    CHECK(r.app->settings().sound == "Caf\xC3\xA9 1" && !r.app->edited());
    r.relaunch();
    CHECK(r.app->settings().mine.size() == 1 && r.engine->params.on(P::echo_on));
    CHECK(r.app->rename_sound("Caf\xC3\xA9 1", "Stage"));
    CHECK(!r.app->rename_sound("Stage", "Dreamy") && r.says("name"));
    CHECK(!r.app->save_sound("Polished") && !r.app->save_sound("  "));
    r.app->delete_sound("Stage");
    CHECK(r.app->settings().sound == "Polished" && r.app->settings().mine.empty() && !r.engine->params.on(P::echo_on));
}
TEST(deleting_a_sound_asks_once_more) {
    AppRig r;
    r.app->save_sound("Loud");
    View v(*r.app);                                          // opens on Mine, since that sound is in use
    click(v, "Delete");
    CHECK(r.app->settings().mine.size() == 1);
    click(v, "Really?");
    CHECK(r.app->settings().mine.empty());
}
TEST(escape_leaves_naming_without_saving) {
    AppRig r;
    View v(*r.app);
    click(v, "Mine");
    click(v, "+ Save current");
    type(v, L"abc");
    v.key(VK_ESCAPE, false);
    v.sync();
    CHECK(r.app->settings().mine.empty() && find<Button>(v, "+ Save current") && !find<Button>(v, "Save"));
}
TEST(set_level) {
    AppRig r;
    r.fake->feed("mic", sine(440, 1, -30));
    r.app->begin_set_level();
    CHECK(r.says("TURN ON"));
    r.app->set_on(true);
    r.app->begin_set_level();
    r.run(2);
    CHECK(r.says("Sing"));
    CHECK(r.engine->params.get(P::input_gain_db) == 0);
    r.run(4);
    CHECK_NEAR(r.engine->params.get(P::input_gain_db), 18, 0.5);
    r.app->begin_set_level();                                // again: same answer, not added on top
    r.run(6);
    CHECK_NEAR(r.engine->params.get(P::input_gain_db), 18, 0.5);
    r.fake->feed("mic", silence(1));
    r.app->begin_set_level();
    r.run(6);
    CHECK_NEAR(r.engine->params.get(P::input_gain_db), 18, 0.5);
    CHECK(r.says("I couldn't hear anything"));
}
TEST(gain_is_per_mic) {
    AppRig r;
    r.fake->feed("mic", sine(440, 1, -30));
    r.app->set_on(true);
    r.app->begin_set_level();
    r.run(6);
    r.app->choose_mic("cam");
    r.run(0.3);
    CHECK(r.engine->params.get(P::input_gain_db) == 0);
    r.app->choose_mic("mic");
    r.run(0.3);
    CHECK_NEAR(r.engine->params.get(P::input_gain_db), 18, 0.5);
    r.relaunch();
    r.run(0.3);
    CHECK_NEAR(r.engine->params.get(P::input_gain_db), 18, 0.5);
}
TEST(headphone_note_shows_once) {
    AppRig r;
    r.app->set_on(true);
    r.app->set_monitor(true);
    CHECK(r.says("headphones"));
    r.run(20);
    CHECK(!r.says("headphones"));
    r.app->set_monitor(false);
    r.app->set_monitor(true);
    CHECK(!r.says("headphones"));
    r.relaunch();
    r.app->set_monitor(true);
    CHECK(!r.says("headphones"));
}
TEST(help_names_cable_output) {
    const std::string h = help_text();
    for (const char* w : {"CABLE Output", "DISCORD", "VRCHAT", "AUDACITY", "Noise Suppression", "3.5 mm", "real microphone"}) CHECK(h.find(w) != std::string::npos);
}
TEST(full_window_never_overlaps) {
    AppRig r;
    r.app->set_panel(Panel::clean);
    r.app->edit(P::eq_low, 3);
    View v(*r.app);
    for (int pass = 0; pass < 2; ++pass) {
        auto& all = v.controls();
        for (size_t i = 0; i < all.size(); ++i) {
            const Box a = all[i]->box;
            if (!all[i]->visible || dynamic_cast<TitleStrip*>(all[i].get())) continue;
            CHECK(a.x >= 0 && a.x + a.w <= View::WIDTH && a.y >= 0 && a.y + a.h <= v.height());
            for (size_t j = i + 1; j < all.size(); ++j) {
                const Box b = all[j]->box;
                if (all[j]->visible) CHECK(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y);
            }
        }
        if (pass == 0) click(v, "Save as...");
    }
}

TEST(messages_win_over_hints) {
    AppRig r;
    r.app->set_on(true);
    r.app->set_panel(Panel::devices);
    View v(*r.app);
    const auto shown = [&](const std::string& t) {
        for (auto& c : v.controls()) if (auto* l = dynamic_cast<Label*>(c.get()); l && l->visible && l->text.find(t) != std::string::npos) return true;
        return false;
    };
    for (auto [name, text] : {std::pair("HEAR MYSELF", "headphones"), std::pair("Set mic level", "Sing now")}) {
        Button* b = find<Button>(v, name);
        v.mouse_move(b->box.x + 9, b->box.y + 9);           // the mouse is still there after a click
        click(v, name);
        r.run(0.1);
        v.sync();
        CHECK(shown(text));
    }
}
TEST(a_press_taken_away_does_nothing) {
    AppRig r;
    View v(*r.app);
    const Button* b = find<Button>(v, "MUTE");
    v.mouse_down(b->box.x + 5, b->box.y + 5);
    v.mouse_cancel();
    CHECK(!r.app->muted() && !b->down);
}
