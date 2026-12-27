// The window on every kind of monitor.
#include "app/fit.h"
#include "app/view.h"
#include "model_rig.h"
#include <cmath>

namespace {
Needs needs_of(View& v) { return v.needs(); }
int height(const Needs& n, const Fit& f) { return int(std::ceil(float(f.columns == 2 ? n.height2 : n.height1) * f.scale)); }
int width(const Fit& f) { return int(std::ceil(float(f.width) * f.scale)); }
void no_overlaps(View& v, int w) {
    auto& all = v.controls();
    for (size_t i = 0; i < all.size(); ++i) {
        const Box a = all[i]->box;
        if (!all[i]->visible) continue;
        CHECK(a.w > 0 && a.h > 0 && a.x >= 0 && a.x + a.w <= w && a.y >= 0 && a.y + a.h <= v.height());
        for (size_t j = i + 1; j < all.size(); ++j) {
            const Box b = all[j]->box;
            if (all[j]->visible) CHECK(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y);
        }
    }
}
}

TEST(everything_fits_on_every_monitor) {
    AppRig r;
    for (int open = 0; open < 7; ++open) {              // every drawer, and then the guide
        r.app->set_panel(Panel(open % 6));
        r.app->set_guide(open == 6);
        View v(*r.app);
        const Needs n = needs_of(v);
        // room in pixels, without the taskbar and the window's own title bar; the first two are the user's
        for (auto [w, h, scale] : {std::tuple{3840, 2040, 1.5f}, {2560, 1340, 1.25f}, {1920, 1000, 1.0f}, {1920, 990, 1.25f}, {1600, 820, 1.0f}, {1366, 690, 1.0f}, {1080, 1840, 1.0f}}) {
            const Fit f = within(w, h, n, scale, {1, scale, View::WIDTH});
            CHECK_OP(height(n, f), <=, h);
            CHECK_OP(width(f), <=, w);
            CHECK_OP(f.scale, >=, SMALLEST * scale - 1e-4f);
            CHECK_OP(f.scale, <=, scale + 1e-4f);
        }
        const Fit f = within(2560, 1340, n, 1.25f, {1, 1.25f, View::WIDTH});        // the second monitor needs no shrinking
        CHECK_NEAR(f.scale, 1.25, 1e-4);
        CHECK(f.columns == (open == 1 ? 2 : 1));            // Adjust is the tall one
        CHECK((within(3840, 2040, n, 1.5f, {1, 1.5f, View::WIDTH}) == Fit{1, 1.5f, View::WIDTH}));    // and the main one stays as it was
    }
}
TEST(a_wish_is_kept_when_there_is_room) {
    const Needs n{660, 900, 1304, 700};
    CHECK((within(3000, 1300, n, 1, {1, 1.2f, 800}) == Fit{1, 1.2f, 800}));
    CHECK((within(3000, 1300, n, 1, {2, 1, 1400}) == Fit{2, 1, 1400}));
    CHECK((within(1350, 1300, n, 1, {2, 1, 1400}) == Fit{2, 1, 1350}));                // only the extra width goes
    CHECK((within(3000, 800, n, 1, {1, 1, 660}) == Fit{2, 1, 1304}));                  // too tall, so side by side
    const Needs closed{660, 500, 1304, 0};
    CHECK((within(3000, 1300, closed, 1, {2, 1, 1304}) == Fit{1, 1, 660}));            // nothing to put beside
}
TEST(dragging_an_edge_resizes_the_contents) {
    const Needs n{660, 1000, 1304, 700};
    const Fit same = fill(660, 1000, n, 1);
    CHECK((same == Fit{1, 1, 660}));
    CHECK_NEAR(fill(990, 1500, n, 1).scale, 1.5, 0.01);
    CHECK_NEAR(fill(600, 800, n, 1).scale, 0.8, 0.01);
    const Fit wider = fill(800, 1000, n, 1);                            // a bit wider: the controls stretch
    CHECK(wider.columns == 1 && wider.width == 800);
    CHECK(fill(1500, 800, n, 1).columns == 2);                          // much wider: side by side
    CHECK_NEAR(fill(200, 200, n, 1).scale, SMALLEST, 1e-4);
    const Fit tiny = fill(700, 300, n, 1);                              // it scrolls down, but nothing is cut off at the side
    CHECK(tiny.columns == 1 && float(tiny.width) * tiny.scale <= 700.5f);
    CHECK_NEAR(fill(9000, 9000, n, 1.5f).scale, 1.5 * LARGEST, 1e-4);
    CHECK(fill(3000, 1500, {660, 500, 1304, 0}, 1).columns == 1);
}
TEST(contents_never_overlap_at_any_width) {
    AppRig r;
    for (int open = 0; open < 7; ++open) {              // every drawer, and then the guide
        r.app->set_panel(Panel(open % 6));
        r.app->set_guide(open == 6);
        View v(*r.app);
        for (auto [w, columns] : {std::pair{660, 1}, {731, 1}, {1000, 1}, {1304, 2}, {1555, 2}}) {
            v.arrange(w, columns);
            CHECK(v.width() == w && v.columns() == (open % 6 ? columns : 1));
            no_overlaps(v, w);
            v.sync();
            CHECK(v.width() == w);
            no_overlaps(v, w);
        }
        const Needs n = v.needs();
        CHECK((n.height2 == 0) == (open % 6 == 0));
        if (open == 1) CHECK_OP(n.height2, <, n.height1 * 2 / 3);
    }
}
TEST(window_size_is_remembered) {
    AppRig r;
    r.app->set_size(1.3f, 900, 2);
    r.relaunch();
    CHECK_NEAR(r.app->settings().zoom, 1.3, 1e-4);
    CHECK(r.app->settings().width == 900 && r.app->settings().columns == 2);
}
