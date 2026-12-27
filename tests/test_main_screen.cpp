// The tabs and the first-time guide, driven by clicks.
#include "app/effects.h"
#include "app/guide.h"
#include "app/sounds.h"
#include "app/view.h"
#include "model_rig.h"

namespace {
template <class T> T* find(View& v, const std::string& text) {
    for (auto& c : v.controls()) if (auto* x = dynamic_cast<T*>(c.get()); x && x->visible && x->text == text) return x;
    return nullptr;
}
bool click(View& v, const std::string& text) {
    v.sync();
    Button* b = find<Button>(v, text);
    if (!b) { fail_check(__FILE__, __LINE__, "no button " + text); return false; }
    v.mouse_down(b->box.x + 8, b->box.y + 8);
    v.mouse_up(b->box.x + 8, b->box.y + 8);
    v.sync();
    return true;
}
bool shows(View& v, const std::string& t) {
    v.sync();
    for (auto& c : v.controls()) if (auto* l = dynamic_cast<Label*>(c.get()); l && l->visible && l->text.find(t) != std::string::npos) return true;
    return false;
}
template <class T> int count(View& v) { int n = 0; for (auto& c : v.controls()) n += c->visible && dynamic_cast<T*>(c.get()); return n; }
}

TEST(every_preset_can_be_picked) {
    AppRig r;
    View v(*r.app);
    for (auto& b : built_in()) {
        click(v, b.group);
        click(v, b.name);
        CHECK(r.app->settings().sound == b.name && !r.app->edited());
        CHECK(find<Button>(v, b.name)->on);
        CHECK(find<Button>(v, b.name)->detail == b.about);
    }
}
TEST(main_screen_stays_simple) {
    AppRig r;
    View v(*r.app);
    CHECK(count<Slider>(v) == 0 && count<Check>(v) == 0 && count<Drop>(v) == 0 && count<Meter>(v) == 2);
}
TEST(one_tab_at_a_time) {
    AppRig r;
    View v(*r.app);
    const std::pair<const char*, Panel> all[] = {{"Adjust", Panel::adjust}, {"Voices", Panel::voices}, {"Pitch and key", Panel::pitch}, {"Settings", Panel::devices}, {"About", Panel::about}, {"Sounds", Panel::sounds}};
    for (auto [name, panel] : all) {
        click(v, name);
        CHECK(r.app->settings().panel == panel);
        for (auto [other, _] : all) CHECK(find<Tab>(v, other)->on == (std::string(other) == name));
        CHECK((find<Button>(v, "Polished") != nullptr) == (panel == Panel::sounds));       // the presets are only on their own tab
    }
}
TEST(levels_always_show_at_the_top) {
    AppRig r;
    r.fake->feed("mic", voice(220, 1));
    r.app->set_on(true);
    r.run(1);
    View v(*r.app);
    for (int open = 0; open < 11; ++open) {                  // every page, and then the guide
        r.app->set_panel(Panel(open % 10));
        r.app->set_guide(open == 10);
        v.sync();
        int n = 0;
        for (auto& c : v.controls()) if (auto* m = dynamic_cast<Meter*>(c.get()); m && m->visible && m->box.y + m->box.h <= 34) { ++n; CHECK_OP(m->db, >, -40); }
        CHECK(n == 2);
        const Label* late = nullptr;                         // and beside them, how late others hear you
        for (auto& c : v.controls()) if (auto* l = dynamic_cast<Label*>(c.get()); l && l->visible && l->box.y < 34 && l->text.ends_with(" ms")) late = l;
        CHECK(late && std::atoi(late->text.c_str()) > 0 && late->box.x > find<Label>(v, "Out")->box.x + 100);
    }
    r.app->set_guide(false);
    r.app->set_on(false);
    CHECK(shows(v, "-- ms"));
}
TEST(preset_texts_fit_their_tiles) {
    AppRig r;
    View v(*r.app);
    const HDC dc = CreateCompatibleDC(nullptr);
    for (auto& b : built_in()) {
        click(v, b.group);
        const Button* t = find<Button>(v, b.name);
        for (bool segoe : {false, true}) CHECK_OP(Canvas(dc, 1, KRANTU, segoe).text_height(t->detail, t->box.w - 2 * DETAIL_MARGIN, {8}), <=, t->box.h - 35);
    }
    DeleteDC(dc);
}
TEST(picking_a_preset_keeps_the_voice) {
    AppRig r;
    r.app->load_voice(r.pth("a.pth"));
    CHECK(r.ready());
    View v(*r.app);
    click(v, "Fun");
    click(v, "Monster");
    CHECK(!r.app->settings().voice.empty() && r.engine->voice().state() == VoiceStage::ready);
}
TEST(a_harmony_preset_offers_the_key) {
    AppRig r;
    View v(*r.app);
    CHECK(!find<Button>(v, "Choose key"));
    click(v, "Layers");
    click(v, "Choir");
    CHECK(shows(v, "need your key"));
    click(v, "Choose key");
    CHECK(r.app->settings().panel == Panel::pitch);
    r.app->set_key(2, false);
    v.sync();
    CHECK(!find<Button>(v, "Choose key"));
    click(v, "Sounds");
    CHECK(!find<Button>(v, "Choose key"));
}
TEST(saving_from_the_tiles) {
    AppRig r;
    View v(*r.app);
    click(v, "Fun");
    click(v, "Robot");
    click(v, "Mine");
    click(v, "+ Save current");
    for (wchar_t c : std::wstring(L"Beep")) v.type(c);
    click(v, "Save");
    CHECK(r.app->settings().sound == "Beep" && find<Button>(v, "Beep")->on);
    click(v, "Rename");
    for (int i = 0; i < 4; ++i) v.key(VK_BACK, false);
    for (wchar_t c : std::wstring(L"Boop")) v.type(c);
    v.key(VK_RETURN, false);
    v.sync();
    CHECK(r.app->settings().mine.contains("Boop") && r.app->settings().mine.size() == 1);
    click(v, "Sing");
    CHECK(!find<Button>(v, "Rename"));                       // only next to the sounds it works on
}
TEST(many_saved_sounds_all_get_a_tile) {
    AppRig r;
    for (int i = 0; i < 30; ++i) r.app->save_sound("Sound " + std::to_string(i));
    View v(*r.app);
    CHECK(count<Button>(v) >= 31 + 12 + 4 + 7);
    const int before = v.height();
    for (int i = 0; i < 30; ++i) {
        Button* b = find<Button>(v, "Sound " + std::to_string(i));
        CHECK(b && b->box.y + b->box.h <= v.height());
    }
    click(v, "Sing");
    CHECK(v.height() < before);                              // the window follows
}
TEST(guide_is_for_new_people) {
    Temp t;
    CHECK(!load(t.dir).guide_done);
    save(t.dir, Settings{});
    CHECK(!load(t.dir).guide_done);                          // closed halfway: it comes back
    AppRig r;
    r.app->set_guide(true);
    r.relaunch();
    CHECK(r.app->guide());
    View v(*r.app);
    click(v, "Skip");
    CHECK(!r.app->guide() && find<Button>(v, "Polished"));
    r.relaunch();
    CHECK(!r.app->guide());
}
TEST(guide_goes_through_setting_up) {
    AppRig r;
    View v(*r.app);
    click(v, "Settings");
    click(v, "Options");
    click(v, "Set-up guide");
    CHECK(shows(v, "Step 1 of 4") && !find<Button>(v, "Back") && !find<Button>(v, "Polished"));
    click(v, "TURN ON");
    CHECK(r.app->settings().on);
    r.run(0.3);
    v.sync();
    for (auto& c : v.controls()) if (auto* m = dynamic_cast<Meter*>(c.get()); m && m->visible) CHECK_OP(m->db, >, -30);
    const int tall = v.height();
    click(v, "Next");
    click(v, "Set mic level");
    r.run(0.2);
    CHECK(shows(v, "Sing now"));
    r.run(6);
    CHECK(shows(v, "Mic level set"));
    click(v, "Next");
    CHECK(shows(v, "choose CABLE Output as the microphone") && !find<Button>(v, "Open the VB-CABLE page"));
    click(v, "Next");
    click(v, "HEAR MYSELF");
    CHECK(r.app->monitoring() && v.height() == tall);
    click(v, "Back");
    CHECK(shows(v, "Step 3 of 4"));
    click(v, "Next");
    click(v, "Done");
    CHECK(!r.app->guide() && find<Button>(v, "Polished"));
}
TEST(guide_helps_to_get_the_cable) {
    AppRig r(false);
    r.app->choose_cable("tv");                               // anything may be chosen, but that isn't a cable
    r.app->set_guide(true);
    View v(*r.app);
    std::wstring page;
    v.open_page = [&](const wchar_t* p) { page = p; };
    click(v, "Next");
    click(v, "Next");
    CHECK(shows(v, "Install VB-CABLE"));
    click(v, "Open the VB-CABLE page");
    CHECK(page == CABLE_PAGE);
    r.fake->add({"cable", "CABLE Input (VB-Audio Virtual Cable)", 48000, 2}, true);      // installed meanwhile
    r.run(0.3);
    CHECK(shows(v, "Tell your other programs") && !find<Button>(v, "Open the VB-CABLE page"));
}
TEST(guide_text_fits) {
    AppRig r;
    r.app->set_guide(true);
    View v(*r.app);
    const HDC dc = CreateCompatibleDC(nullptr);
    for (bool segoe : {false, true}) for (int step = 0; step < GUIDE_STEPS; ++step) for (bool yes : {false, true}) {
        Canvas c(dc, 1, KRANTU, segoe);
        CHECK_OP(c.text_height(guide_page(step, yes, yes).text, View::WIDTH - 60, {11, false}), <=, step == guide_programs ? 150 : 84);
    }
    DeleteDC(dc);
}

TEST(about_shows_the_art_with_its_artist) {
    AppRig r;
    View v(*r.app);
    std::wstring page;
    v.open_page = [&](const wchar_t* p) { page = p; };
    CHECK(!shows(v, "Kanata10"));
    click(v, "Settings");
    click(v, "About");
    CHECK(shows(v, "Art by Kanata10") && count<ArtCard>(v) == 1);
    for (auto& c : v.controls()) if (auto* p = dynamic_cast<ArtCard*>(c.get())) CHECK(p->visible && p->bitmap && p->wide == 661 && p->high == 800);
    click(v, "Open the GitHub page");
    CHECK(page == HOME_PAGE);
    const HDC dc = CreateCompatibleDC(nullptr);
    for (bool segoe : {false, true}) {
        Canvas c(dc, 1, KRANTU, segoe);
        for (auto& x : v.controls()) if (auto* l = dynamic_cast<Label*>(x.get()); l && l->visible && l->wrap) CHECK_OP(c.text_height(l->text, l->box.w, l->type), <=, l->box.h);
    }
    DeleteDC(dc);
    r.relaunch();
    CHECK(r.app->settings().panel == Panel::about);
}

TEST(tabs_inside_a_tab) {
    AppRig r;
    View v(*r.app);
    CHECK(!find<Button>(v, "Devices"));
    click(v, "Settings");
    CHECK(find<Button>(v, "Set mic level") && !shows(v, "Kanata10") && !find<Check>(v, "Shortcut keys"));
    click(v, "Options");
    CHECK(!find<Button>(v, "Set mic level") && find<Check>(v, "Shortcut keys") && find<Button>(v, "Settings")->on);
    click(v, "Settings");                                    // already there, so nothing moves
    CHECK(r.app->settings().panel == Panel::options);
    click(v, "Adjust");
    CHECK(count<Slider>(v) == 3 && count<Check>(v) == 0);
    int switches = 0;
    for (const char* tab : {"Clean-up", "Effects", "Special"}) {
        click(v, tab);
        CHECK(find<Button>(v, tab)->on && find<Button>(v, "Adjust")->on);
        switches += count<Check>(v);
    }
    int all = 0;
    for (auto& g : effect_groups()) for (auto& row : g.rows) all += row.on.has_value();
    CHECK(switches == all);                                  // nothing got lost between the tabs
}
