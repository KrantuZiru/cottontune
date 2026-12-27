#include "app/pace.h"
#include "app/view.h"
#include "model_rig.h"

TEST(never_more_than_60_pictures_a_second) {
    for (double every : {1.0, 7.0, 15.6}) {                 // a fast mouse, a slow one, the timer alone
        Pace p;
        int drawn = 0;
        double last = -1000;
        for (double t = 0; t < 1000; t += every) if (p.ready(t)) {
            CHECK_OP(t - last, >=, 1000.0 / 60 - 1e-6);
            last = t;
            ++drawn;
        }
        CHECK_OP(drawn, <=, 60);
        CHECK_OP(drawn, >=, 30);
    }
}

TEST(ticks_keep_time_on_an_uneven_timer) {
    for (double every : {15.6, 31.2, 46.9}) {
        Beat b;
        int ticks = 0;
        for (double t = 5000; t < 15000; t += every) ticks += b.due(t);
        CHECK_NEAR(ticks, 300, 2);
    }
}

TEST(a_long_pause_is_not_made_up_for) {                     // the PC slept, or a window was dragged
    Beat b;
    b.due(0);
    CHECK_OP(b.due(60000), <=, 3);
    CHECK_OP(b.due(60016), <=, 1);
}

namespace {
constexpr int W = 900, H = 1700;
struct Sheet {                                              // a bitmap of either kind, looked at the same way
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bmp;
    explicit Sheet(int height) {                            // 0: Windows' own kind. Otherwise plain memory, upside down if positive
        const HDC screen = GetDC(nullptr);
        BITMAPINFO b{};
        b.bmiHeader = {sizeof(BITMAPINFOHEADER), W, height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* p = nullptr;
        bmp = height ? CreateDIBSection(dc, &b, DIB_RGB_COLORS, &p, nullptr, 0) : CreateCompatibleBitmap(screen, W, H);
        ReleaseDC(nullptr, screen);
        SelectObject(dc, bmp);
        PatBlt(dc, 0, 0, W, H, BLACKNESS);
    }
    ~Sheet() { DeleteDC(dc); DeleteObject(bmp); }
    std::vector<uint32_t> pixels() const {
        std::vector<uint32_t> v(size_t(W) * H);
        BITMAPINFO b{};
        b.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        const HDC other = CreateCompatibleDC(nullptr);
        GdiFlush();
        GetDIBits(other, bmp, 0, H, v.data(), &b, DIB_RGB_COLORS);
        DeleteDC(other);
        for (auto& x : v) x &= 0xffffff;
        return v;
    }
};
}

TEST(both_ways_of_drawing_give_the_same_picture) {
    AppRig r;
    r.fake->feed("mic", voice([](float t) { return 220 + 60 * std::sin(3 * t); }, 4));
    r.app->set_panel(Panel::adjust);
    r.app->set_on(true);
    r.run(3);
    View v(*r.app);
    v.key(VK_TAB, false);
    for (bool old_look : {false, true}) for (float scale : {0.7f, 1.0f, 1.25f}) for (int scrolled : {0, 137}) {
        r.app->set_look(old_look, false);
        v.sync();
        std::vector<uint32_t> want;
        for (int height : {0, -H, H}) {
            Sheet s(height);
            SetViewportOrgEx(s.dc, 0, -scrolled, nullptr);
            v.paint(s.dc, scale);
            v.paint(s.dc, scale, Box{40, 60, 300, 700});    // part of it again: nothing may change outside or inside
            const auto got = s.pixels();
            if (want.empty()) want = got;
            else CHECK(got == want);
        }
    }
}
