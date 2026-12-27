// The window on every kind of monitor.
#include "app/fit.h"
#include "app/view.h"
#include "model_rig.h"
#include <cmath>

namespace {
int height(const Needs& n, const Fit& f) { return int(std::ceil(float(n.height) * f.scale)); }
int width(const Fit& f) { return int(std::ceil(float(f.width) * f.scale)); }
void no_overlaps(View& v, int w) {
    auto& all = v.controls();
    for (size_t i = 0; i < all.size(); ++i) {
        const Box a = all[i]->box;
        if (!all[i]->visible || dynamic_cast<TitleStrip*>(all[i].get())) continue;       // the levels are drawn on the title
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
    for (int open = 0; open < 11; ++open) {              // every page, and then the guide
        r.app->set_panel(Panel(open % 10));
        r.app->set_guide(open == 10);
        View v(*r.app);
        const Needs n = v.needs();
        // room in pixels, without the taskbar and the window's own title bar; the first two are the user's
        for (auto [w, h, scale] : {std::tuple{3840, 2040, 1.5f}, {2560, 1340, 1.25f}, {1920, 1000, 1.0f}, {1920, 990, 1.25f}, {1600, 820, 1.0f}, {1366, 690, 1.0f}, {1080, 1840, 1.0f}}) {
            const Fit f = within(w, h, n, scale, {scale, View::WIDTH});
            CHECK_OP(height(n, f), <=, h);
            CHECK_OP(width(f), <=, w);
            CHECK_OP(f.scale, >=, SMALLEST * scale - 1e-4f);
            CHECK_OP(f.scale, <=, scale + 1e-4f);
        }
        const Fit f = within(2560, 1340, n, 1.25f, {1.25f, View::WIDTH});        // the second monitor needs no shrinking
        CHECK_NEAR(f.scale, 1.25, 1e-4);
        CHECK((within(3840, 2040, n, 1.5f, {1.5f, View::WIDTH}) == Fit{1.5f, View::WIDTH}));    // and the main one stays as it was
    }
}
TEST(a_wish_is_kept_when_there_is_room) {
    const Needs n{660, 600};
    CHECK((within(3000, 1300, n, 1, {1.2f, 800}) == Fit{1.2f, 800}));
    CHECK((within(700, 1300, n, 1, {1, 1400}) == Fit{1, 700}));                         // only the extra width goes
    const Fit low = within(3000, 480, n, 1, {1, 660});                                 // too tall, so smaller
    CHECK(low.width == 660 && std::abs(low.scale - 0.8f) < 0.01f);
}
TEST(dragging_an_edge_resizes_the_contents) {
    const Needs n{660, 1000};
    CHECK((fill(660, 1000, n, 1) == Fit{1, 660}));
    CHECK_NEAR(fill(990, 1500, n, 1).scale, 1.5, 0.01);
    CHECK_NEAR(fill(600, 800, n, 1).scale, 0.8, 0.01);
    CHECK(fill(800, 1000, n, 1).width == 800);                          // a bit wider: the controls stretch
    CHECK_NEAR(fill(200, 200, n, 1).scale, SMALLEST, 1e-4);
    const Fit tiny = fill(700, 300, n, 1);                              // it scrolls down, but nothing is cut off at the side
    CHECK(float(tiny.width) * tiny.scale <= 700.5f);
    CHECK_NEAR(fill(9000, 9000, n, 1.5f).scale, 1.5 * LARGEST, 1e-4);
}
TEST(contents_never_overlap_at_any_width) {
    AppRig r;
    r.app->load_voice(r.pth("a.pth"));
    for (int open = 0; open < 11; ++open) {              // every page, and then the guide
        r.app->set_panel(Panel(open % 10));
        r.app->set_guide(open == 10);
        View v(*r.app);
        for (int w : {660, 731, 1000, 1555}) {
            v.arrange(w);
            CHECK(v.width() == w);
            no_overlaps(v, w);
            v.sync();
            CHECK(v.width() == w);
            no_overlaps(v, w);
        }
    }
}
TEST(every_page_is_as_high_as_the_others) {
    AppRig r;
    View v(*r.app);
    const int height = v.height();
    CHECK_OP(height, <=, 600);
    for (int open = 0; open < 11; ++open) {
        r.app->set_panel(Panel(open % 10));
        r.app->set_guide(open == 10);
        v.sync();
        CHECK(v.height() == height && v.needs().height == height);
    }
}
TEST(window_size_is_remembered) {
    AppRig r;
    r.app->set_size(1.3f, 900);
    r.relaunch();
    CHECK_NEAR(r.app->settings().zoom, 1.3, 1e-4);
    CHECK(r.app->settings().width == 900);
}
