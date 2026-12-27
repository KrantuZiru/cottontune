#include "app/view.h"
#include "model_rig.h"

static void click(View& v, const Control& c) {
    const int x = c.box.x + c.box.w / 2, y = c.box.y + c.box.h / 2;
    v.mouse_down(x, y);
    v.mouse_up(x, y);
    v.sync();
}
static Button* button(View& v, const std::string& text) {
    for (auto& c : v.controls()) if (auto* b = dynamic_cast<Button*>(c.get()); b && b->text == text) return b;
    return nullptr;
}

TEST(buttons_drive_the_app) {
    AppRig r;
    View v(*r.app);
    click(v, *button(v, "TURN ON"));
    CHECK(r.app->settings().on);
    CHECK(button(v, "ON") && button(v, "ON")->on);
    click(v, *button(v, "MY REAL VOICE"));
    CHECK(r.app->settings().bypass);
    click(v, *button(v, "MUTE"));
    CHECK(r.app->muted());
    click(v, *button(v, "HEAR MYSELF"));
    CHECK(r.app->monitoring());
}

TEST(letting_go_outside_a_button_does_nothing) {
    AppRig r;
    View v(*r.app);
    const Box b = button(v, "MUTE")->box;
    v.mouse_down(b.x + 5, b.y + 5);
    v.mouse_move(b.x + 5, b.y + 300);
    v.mouse_up(b.x + 5, b.y + 300);
    CHECK(!r.app->muted());
}

TEST(everything_works_from_the_keyboard) {
    AppRig r;
    View v(*r.app);
    size_t can = 0;
    for (auto& c : v.controls()) can += c->takes_focus() && c->visible && c->enabled;
    std::vector<Control*> seen;
    for (size_t i = 0; i < can; ++i) { v.key(VK_TAB, false); seen.push_back(v.focused()); }
    std::sort(seen.begin(), seen.end());
    CHECK(std::unique(seen.begin(), seen.end()) == seen.end());
    while (v.focused() != button(v, "MUTE")) v.key(VK_TAB, true);
    v.key(VK_SPACE, false);
    CHECK(r.app->muted());
}

TEST(slider_steps_and_limits) {
    Slider s;
    s.min = -10; s.max = 10; s.step = 0.5f; s.home = 2;
    s.box = {0, 0, 300, 20};
    s.key(VK_RIGHT); CHECK_NEAR(s.value, 0.5, 1e-6);
    s.press(5000, 5); CHECK_NEAR(s.value, 10, 1e-6);
    s.press(-50, 5); CHECK_NEAR(s.value, -10, 1e-6);
    s.key(VK_HOME); CHECK_NEAR(s.value, 2, 1e-6);
}

TEST(controls_never_overlap) {
    AppRig r;
    View v(*r.app);
    auto& all = v.controls();
    for (size_t i = 0; i < all.size(); ++i) {
        const Box a = all[i]->box;
        if (!all[i]->visible || dynamic_cast<TitleStrip*>(all[i].get())) continue;       // the levels are drawn on the title
        CHECK(a.x >= 0 && a.x + a.w <= View::WIDTH && a.y >= 0 && a.y + a.h <= v.height());
        for (size_t j = i + 1; j < all.size(); ++j) {
            const Box b = all[j]->box;
            if (all[j]->visible) CHECK(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y);
        }
    }
}
