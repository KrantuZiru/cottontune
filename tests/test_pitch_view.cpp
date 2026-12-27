#include "app/pitch_view.h"
#include "app/view.h"
#include "model_rig.h"
#include "songs.h"

namespace {
template <class T> T* only(View& v) {
    for (auto& c : v.controls()) if (auto* x = dynamic_cast<T*>(c.get())) return x;
    return nullptr;
}
Button* button(View& v, const std::string& text) {
    for (auto& c : v.controls()) if (auto* b = dynamic_cast<Button*>(c.get()); b && b->visible && b->text == text) return b;
    return nullptr;
}
void click(View& v, const Control* c) {
    CHECK(c != nullptr);
    if (!c) return;
    const int x = c->box.x + c->box.w / 2, y = c->box.y + c->box.h / 2;
    v.mouse_down(x, y);
    v.mouse_up(x, y);
    v.sync();
}
bool shows(View& v, const std::string& t) {
    for (auto& c : v.controls()) if (auto* l = dynamic_cast<Label*>(c.get()); l && l->visible && l->text.find(t) != std::string::npos) return true;
    return false;
}
}

TEST(notes_are_named_like_a_piano) {
    CHECK(note_name(60) == "C4");
    CHECK(note_name(69) == "A4");
    CHECK(note_name(46) == "A#2");
    CHECK(note_name(59) == "B3");
}

TEST(closeness_is_said_in_words) {
    CHECK(how_close(0) == "In tune");
    CHECK(how_close(-5) == "In tune");
    CHECK(how_close(12.4f) == "12\u00A2 sharp (too high)");
    CHECK(how_close(-31) == "31\u00A2 flat (too low)");
}

TEST(graph_follows_the_voice_and_stays_put_for_small_moves) {
    PitchGraph g;
    CHECK(g.empty());
    g.trail.assign(800, 0.0f);
    CHECK(g.empty());
    g.trail.assign(800, 74.0f);
    CHECK(!g.empty());
    for (int i = 0; i < 90; ++i) g.follow();                // 3 s
    CHECK(74 > g.low + 2 && 74 < g.low + PitchGraph::SPAN - 2);
    const float was = g.low;
    g.trail.assign(800, 75.0f);
    g.follow();
    CHECK_NEAR(g.low, was, 1e-6);
}

TEST(pitch_panel_shows_what_is_sung) {
    AppRig r;
    r.app->set_panel(Panel::pitch);
    View v(*r.app);
    NoteBox* n = only<NoteBox>(v);
    PitchGraph* g = only<PitchGraph>(v);
    CHECK(n && g);
    if (!n || !g) return;
    CHECK(n->visible && g->visible);
    CHECK(n->idle.find("Turn the app on") != std::string::npos);
    r.app->set_on(true);
    r.run(2);
    CHECK(v.sync());
    CHECK(n->note.singing && std::abs(n->note.midi - 69) < 0.1f);
    CHECK(!g->empty());
    CHECK_OP(double(g->trail.size()), <=, double(PitchGraph::POINTS));
}

TEST(two_boxes_show_the_note_before_and_after_tuning) {
    AppRig r;
    r.fake->feed("mic", voice(229, 1));                     // 70 cents above A3
    r.app->choose_sound("Hard tune");
    r.app->set_panel(Panel::pitch);
    r.app->set_on(true);
    View v(*r.app);
    std::vector<NoteBox*> boxes;
    for (auto& c : v.controls()) if (auto* n = dynamic_cast<NoteBox*>(c.get())) boxes.push_back(n);
    CHECK(boxes.size() == 2);
    if (boxes.size() != 2) return;
    r.run(2);
    v.sync();
    CHECK(boxes[0]->visible && boxes[1]->visible && boxes[0]->box.x < boxes[1]->box.x);
    CHECK(boxes[0]->title == "Before tuning" && boxes[1]->title == "After tuning");
    CHECK_NEAR(boxes[0]->note.midi, 57.7, 0.06);
    CHECK_NEAR(boxes[1]->note.midi, 58, 0.03);
    PitchGraph* g = only<PitchGraph>(v);
    CHECK(g->tuned.size() == g->trail.size() && std::abs(g->tuned.back() - 58) < 0.03f);
    r.app->set_bypass(true);
    v.sync();
    CHECK(boxes[1]->title == "After (real voice)");
    r.app->set_bypass(false);
    r.app->edit(P::tune_on, 0);
    v.sync();
    CHECK(boxes[1]->title == "After (autotune off)");
    r.app->load_voice(r.pth("a.pth"));
    CHECK(r.ready());
    v.sync();
    CHECK(boxes[1]->title == "After (new voice)");
}

TEST(pitch_has_a_tab_of_its_own) {
    AppRig r;
    View v(*r.app);
    CHECK(!button(v, "Listen to song"));
    click(v, button(v, "Pitch and key"));
    CHECK(button(v, "Listen to song") && r.app->settings().panel == Panel::pitch);
    click(v, button(v, "Pitch and key"));                    // it stays open, as tabs do
    CHECK(r.app->settings().panel == Panel::pitch);
    click(v, button(v, "Sounds"));
    CHECK(!button(v, "Listen to song"));
}
TEST(graph_shows_the_voice_and_the_new_voice) {
    PitchGraph g;
    for (float after : {48.0f, 60.0f, 84.0f}) {              // an octave below, the same, two octaves above
        g.trail.assign(800, 60.0f);
        g.tuned.assign(800, after);
        for (int i = 0; i < 200; ++i) g.follow();
        for (float m : {60.0f, after}) CHECK(m > g.low + 1 && m < g.low + g.span - 1);
        CHECK_OP(g.span, >=, PitchGraph::SPAN);
    }
    g.tuned.assign(800, 60.0f);
    for (int i = 0; i < 200; ++i) g.follow();
    CHECK_NEAR(g.span, PitchGraph::SPAN, 0.11);              // and closer again
}

TEST(song_key_from_the_window) {
    AppRig r;
    r.app->set_panel(Panel::pitch);
    View v(*r.app);
    r.fake->add_program({"8", "Google Chrome"}, song({9, 1, 0, 0.1f, 3}, 24));
    CHECK(!button(v, "Use this key"));
    click(v, button(v, "Listen to song"));
    CHECK(button(v, "Stop listening") != nullptr);
    r.run(2);
    v.sync();
    CHECK(shows(v, "Listening to Google Chrome"));
    r.run(32);
    v.sync();
    CHECK(shows(v, "Sounds like"));
    CHECK(button(v, "Listen to song") != nullptr);
    CHECK(r.app->settings().key_root == -1);
    click(v, button(v, "Use this key"));
    CHECK(r.app->settings().key_root >= 0);
    CHECK(!button(v, "Use this key"));
}

TEST(program_list_is_fresh_when_opened) {
    AppRig r;
    View v(*r.app);
    r.fake->add_program({"5", "Spotify"}, {});
    std::vector<std::string> seen;
    click(v, button(v, "Pitch and key"));
    v.show_list = [&](Drop& d) { seen.clear(); for (auto& i : d.items) seen.push_back(i.text); };
    for (auto& c : v.controls()) if (auto* d = dynamic_cast<Drop*>(c.get())) {
        d->open(*d);
        if (!seen.empty() && seen.front() == "Spotify") { CHECK(seen.back() == "Everything on this PC"); return; }
    }
    CHECK(!"no program list");
}

TEST(a_still_window_is_not_drawn_again) {
    AppRig r;
    r.fake->feed("mic", silence(1));
    r.app->set_on(true);
    r.run(12);
    View v(*r.app);
    v.sync();
    r.run(0.1);
    CHECK(!v.sync());
}

namespace {
struct Picture {                                 // the window at 125%, in memory
    static constexpr int W = 1630, H = 1700;
    HDC dc = CreateCompatibleDC(nullptr);
    uint32_t* px = nullptr;
    HBITMAP bmp;
    Picture() {
        BITMAPINFO b{};
        b.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* p = nullptr;
        bmp = CreateDIBSection(dc, &b, DIB_RGB_COLORS, &p, nullptr, 0);
        px = static_cast<uint32_t*>(p);
        SelectObject(dc, bmp);
    }
    ~Picture() { DeleteDC(dc); DeleteObject(bmp); }
    std::vector<uint32_t> pixels() const { GdiFlush(); return {px, px + W * H}; }
};
}

TEST(drawing_only_what_changed_gives_the_same_picture) {
    AppRig r;
    r.fake->feed("mic", voice([](float t) { return 220 + 60 * std::sin(3 * t); }, 4));
    r.app->set_on(true);
    r.run(3);
    View v(*r.app);
    Picture kept;
    v.paint(kept.dc, 1.25f);
    for (int i = 0; i < 20; ++i) {
        if (i == 5) r.app->set_polish(90);
        if (i == 8) v.key(VK_TAB, false);
        if (i == 12) r.app->set_mute(true);
        if (i == 15) r.app->set_panel(Panel::pitch);
        if (i == 16) r.app->set_panel(Panel::clean);
        if (i == 17) { v.arrange(1300); PatBlt(kept.dc, 0, 0, Picture::W, Picture::H, BLACKNESS); }     // the window changes size too
        r.run(0.1);
        v.sync();
        for (const Box& b : v.changed()) v.paint(kept.dc, 1.25f, b);
        Picture whole;
        v.paint(whole.dc, 1.25f);
        CHECK(kept.pixels() == whole.pixels());
    }
}

TEST(singing_does_not_redraw_the_buttons) {
    AppRig r;
    r.fake->feed("mic", voice([](float t) { return 220 + 60 * std::sin(3 * t); }, 4));
    r.app->set_on(true);
    r.run(3);
    View v(*r.app);
    click(v, button(v, "Settings"));
    r.run(0.1);
    CHECK(v.sync());
    CHECK(!v.changed().empty());
    const Button* mute = button(v, "MUTE");
    for (const Box& b : v.changed()) CHECK(b.y + b.h < mute->box.y || b.y > mute->box.y + mute->box.h);       // the levels are above them
}
