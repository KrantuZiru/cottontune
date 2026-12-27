#include "app/ui_kit.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <utility>

std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
std::string narrow(const std::wstring& w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

static COLORREF rgb(uint32_t c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }

namespace {
// Fonts are kept, because making one takes longer than most drawing. Each thread has its own.
struct Fonts {
    std::map<std::tuple<int, bool, bool>, HFONT> made;
    ~Fonts() { clear(); }
    void clear() { for (auto& f : made) DeleteObject(f.second); made.clear(); }
    HFONT get(int height, bool bold, bool segoe) {
        HFONT& f = made[{height, bold, segoe}];
        if (!f) f = CreateFontW(-height, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, 0, segoe ? L"Segoe UI" : L"Microsoft Sans Serif");
        return f;
    }
};
thread_local Fonts fonts;

// Bitmaps can be stored from either end, and Windows doesn't say which. So this sets the top left pixel, looks where it
// went, and puts it back.
bool top_row_first(HDC dc, uint32_t* first, uint32_t* last) {
    GdiFlush();
    const uint32_t a = *first, z = *last;
    const int saved = SaveDC(dc);
    SetViewportOrgEx(dc, 0, 0, nullptr);
    SelectClipRgn(dc, nullptr);
    SetPixelV(dc, 0, 0, a & 0xffffff ? 0 : 0xffffff);
    GdiFlush();
    const bool top = *first != a;
    *first = a;
    *last = z;
    RestoreDC(dc, saved);
    return top;
}
}

Canvas::Canvas(HDC dc, float scale, const Theme& theme, bool segoe) : t(theme), dc_(dc), s_(scale), segoe_(segoe) {
    SetBkMode(dc_, TRANSPARENT);
    if (fonts.made.size() > 60) fonts.clear();       // after a lot of resizing. None is in use here
    DIBSECTION d{};
    if (GetObjectW(GetCurrentObject(dc_, OBJ_BITMAP), sizeof d, &d) != sizeof d || d.dsBm.bmBitsPixel != 32 || !d.dsBm.bmBits) return;
    row_ = d.dsBm.bmWidth;
    top_ = static_cast<uint32_t*>(d.dsBm.bmBits);
    if (!top_row_first(dc_, top_, top_ + row_ * (d.dsBm.bmHeight - 1))) { top_ += row_ * (d.dsBm.bmHeight - 1); row_ = -row_; }
    GetViewportOrgEx(dc_, &origin_);
    RECT c{};
    GetClipBox(dc_, &c);
    OffsetRect(&c, int(origin_.x), int(origin_.y));
    const RECT all{0, 0, d.dsBm.bmWidth, d.dsBm.bmHeight};
    IntersectRect(&c, &c, &all);
    clips_.push_back(c);
}
Canvas::~Canvas() { SelectObject(dc_, GetStockObject(SYSTEM_FONT)); }
void Canvas::ink(RECT r, uint32_t c) {
    if (!top_) {
        SetDCBrushColor(dc_, rgb(c));
        FillRect(dc_, &r, HBRUSH(GetStockObject(DC_BRUSH)));
        return;
    }
    OffsetRect(&r, int(origin_.x), int(origin_.y));
    const RECT& in = clips_.back();
    r = {std::max(r.left, in.left), std::max(r.top, in.top), std::min(r.right, in.right), std::min(r.bottom, in.bottom)};
    if (r.left >= r.right || r.top >= r.bottom) return;
    if (std::exchange(waiting_, false)) GdiFlush();
    for (LONG y = r.top; y < r.bottom; ++y) std::fill_n(top_ + row_ * y + r.left, r.right - r.left, c);
}
RECT Canvas::px(Box b) const {
    auto r = [&](int v) { return LONG(std::lround(float(v) * s_)); };
    return {r(b.x), r(b.y), r(b.x + b.w), r(b.y + b.h)};
}
HFONT Canvas::font(Type ty) { return fonts.get(int(std::lround(float(ty.points) * 96 / 72 * s_)), ty.bold, segoe_); }
void Canvas::fill(Box b, uint32_t c) {
    ink(px(b), c);
}
void Canvas::fill_part(Box b, float from, float to, uint32_t c) {
    RECT r = px(b);
    const float w = float(r.right - r.left);
    const LONG l = r.left;
    r.left = l + LONG(w * std::clamp(from, 0.0f, 1.0f));
    r.right = l + LONG(w * std::clamp(to, 0.0f, 1.0f));
    if (r.right > r.left) ink(r, c);
}
void Canvas::gradient(Box b, uint32_t a, uint32_t z) {
    const RECT r = px(b);
    const auto corner = [](LONG x, LONG y, uint32_t c) {
        return TRIVERTEX{x, y, COLOR16((c >> 16 & 255) << 8), COLOR16((c >> 8 & 255) << 8), COLOR16((c & 255) << 8), 0};
    };
    TRIVERTEX v[] = {corner(r.left, r.top, a), corner(r.right, r.bottom, z)};
    GRADIENT_RECT whole{0, 1};
    waiting_ = true;
    GradientFill(dc_, v, 2, &whole, 1, GRADIENT_FILL_RECT_H);
}
void Canvas::edges(RECT& r, uint32_t tl, uint32_t br) {
    const int n = std::max(1, int(std::lround(s_ * (t.bevel ? 2 : 1))));
    for (int i = 0; i < n; ++i) {
        const RECT top{r.left, r.top, r.right, r.top + 1}, lft{r.left, r.top, r.left + 1, r.bottom};
        const RECT bot{r.left, r.bottom - 1, r.right, r.bottom}, rgt{r.right - 1, r.top, r.right, r.bottom};
        ink(top, tl); ink(lft, tl);
        ink(bot, br); ink(rgt, br);
        InflateRect(&r, -1, -1);
    }
}
void Canvas::raised(Box b, uint32_t face) { fill(b, face); RECT r = px(b); edges(r, t.light, t.shadow); }
void Canvas::sunken(Box b, uint32_t face) { fill(b, face); RECT r = px(b); edges(r, t.shadow, t.light); }
void Canvas::outline(Box b, uint32_t c) {
    const RECT r = px(b);
    ink({r.left, r.top, r.right, r.top + 1}, c);
    ink({r.left, r.bottom - 1, r.right, r.bottom}, c);
    ink({r.left, r.top, r.left + 1, r.bottom}, c);
    ink({r.right - 1, r.top, r.right, r.bottom}, c);
}
void Canvas::focus(Box b) { outline(b.inset(3), t.accent2); }
void Canvas::arrow_down(int cx, int cy, uint32_t c) {
    const int n = std::max(3, int(std::lround(4 * s_)));
    const int x = int(std::lround(float(cx) * s_)), y = int(std::lround(float(cy) * s_)) - n / 2;
    for (int i = 0; i < n; ++i) ink({x - n + i, y + i, x + n - i, y + i + 1}, c);
}
void Canvas::text(Box b, const std::string& s, uint32_t c, Type ty, Align a, bool wrap) {
    RECT r = px(b);
    SelectObject(dc_, font(ty));
    SetTextColor(dc_, rgb(c));
    const UINT how = a == Align::center ? DT_CENTER : a == Align::right ? DT_RIGHT : DT_LEFT;
    const std::wstring w = widen(s);
    waiting_ = true;
    DrawTextW(dc_, w.c_str(), int(w.size()), &r, how | DT_NOPREFIX | (wrap ? DT_WORDBREAK : DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS));
}
void Canvas::curve(const std::vector<std::pair<float, float>>& p, int width, uint32_t c) {
    // Upright bars from each point to the next. Windows' own thick lines look the same here and take ten times as long.
    const LONG w = std::max(2L, std::lround(float(width) * s_));
    RECT bar{};
    bool any = false;
    for (size_t i = 0; i < p.size(); ++i) {
        const LONG x = std::lround(p[i].first * s_), y = std::lround(p[i].second * s_), from = i ? std::lround(p[i - 1].second * s_) : y;
        const RECT now{x - w / 2, std::min(y, from) - w / 2, x - w / 2 + w, std::max(y, from) - w / 2 + w};
        if (any && now.top == bar.top && now.bottom == bar.bottom) { bar.right = now.right; continue; }
        if (any) ink(bar, c);
        bar = now;
        any = true;
    }
    if (any) ink(bar, c);
}
void Canvas::picture(Box b, HBITMAP from) {
    BITMAP size{};
    const HDC other = CreateCompatibleDC(dc_);
    if (!other) return;
    if (GetObjectW(from, sizeof size, &size)) {
        const RECT r = px(b);
        const HGDIOBJ was = SelectObject(other, from);
        const int mode = SetStretchBltMode(dc_, HALFTONE);
        POINT start{};
        SetBrushOrgEx(dc_, 0, 0, &start);
        waiting_ = true;
        StretchBlt(dc_, int(r.left), int(r.top), int(r.right - r.left), int(r.bottom - r.top), other, 0, 0, size.bmWidth, size.bmHeight, SRCCOPY);
        SetBrushOrgEx(dc_, int(start.x), int(start.y), nullptr);
        SetStretchBltMode(dc_, mode);
        SelectObject(other, was);
    }
    DeleteDC(other);
}
void Canvas::clip(Box b) {
    const RECT r = px(b);
    SaveDC(dc_);
    IntersectClipRect(dc_, int(r.left), int(r.top), int(r.right), int(r.bottom));
    if (!top_) return;
    const RECT& in = clips_.back();
    const LONG x = origin_.x, y = origin_.y;
    clips_.push_back({std::max(r.left + x, in.left), std::max(r.top + y, in.top), std::min(r.right + x, in.right), std::min(r.bottom + y, in.bottom)});
}
void Canvas::unclip() {
    RestoreDC(dc_, -1);
    if (top_) clips_.pop_back();
}
int Canvas::text_width(const std::string& s, Type ty) {
    SelectObject(dc_, font(ty));
    const std::wstring w = widen(s);
    SIZE z{};
    GetTextExtentPoint32W(dc_, w.c_str(), int(w.size()), &z);
    return int(std::ceil(float(z.cx) / s_));
}
int Canvas::text_height(const std::string& s, int width, Type ty) {
    SelectObject(dc_, font(ty));
    const std::wstring w = widen(s);
    RECT r{0, 0, LONG(float(width) * s_), 0};
    DrawTextW(dc_, w.c_str(), int(w.size()), &r, DT_NOPREFIX | DT_WORDBREAK | DT_CALCRECT);
    return int(std::ceil(float(r.bottom) / s_));
}

ArtCard::ArtCard(int resource) {
    bitmap = HBITMAP(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(resource), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
    BITMAP size{};
    if (bitmap && GetObjectW(bitmap, sizeof size, &size)) { wide = int(size.bmWidth); high = int(size.bmHeight); }
}
void ArtCard::paint(Canvas& c, bool) {
    c.sunken(box, 0xffffff);
    if (!wide || !high) return;
    const Box in = box.inset(4);
    const int w = std::min(in.w, in.h * wide / high), h = w * high / wide;
    c.picture({in.x + (in.w - w) / 2, in.y + (in.h - h) / 2, w, h}, bitmap);
}

void Label::paint(Canvas& c, bool) {
    c.text(box, text, tone == dim ? c.t.dim : tone == accent ? (c.t.bevel ? c.t.accent : c.t.accent2) : tone == title ? (c.t.bevel ? 0x1b1b1b : c.t.dim) : c.t.text, type, align, wrap);
}
void TitleStrip::paint(Canvas& c, bool) {
    c.gradient(box, c.t.strip_a, c.t.strip_b);
    const Box in{box.x + 12, box.y, box.w - 24, box.h};
    c.text(in, left, 0xffffff, {13, true});
}

void Button::paint(Canvas& c, bool focused) {
    const uint32_t lit = danger ? c.t.danger : c.t.accent;
    const uint32_t face = !enabled ? 0x474747 : on ? lit : hot ? c.t.button_hot : c.t.button;
    if (down || on) c.sunken(box, c.t.bevel || enabled ? face : c.t.button);
    else c.raised(box, c.t.bevel || enabled ? face : c.t.button);
    const uint32_t ink = !enabled ? 0x8a8a8a : on && !danger && c.t.bevel ? 0x1b1b1b : on ? 0xffffff : c.t.text;
    if (detail.empty()) c.text(box.inset(4), text, ink, {10, on}, Align::center);
    else {
        c.text({box.x + 6, box.y + 8, box.w - 12, 20}, text, ink, {10, true}, Align::center);
        c.text({box.x + DETAIL_MARGIN, box.y + 31, box.w - 2 * DETAIL_MARGIN, box.h - 35}, detail, on ? ink : c.t.dim, {8}, Align::center, true);
    }
    if (focused) c.focus(box);
}
void Tab::paint(Canvas& c, bool focused) {
    const uint32_t bright = c.t.bevel ? c.t.accent : c.t.accent2;
    if (inner) {
        c.text({box.x, box.y, box.w, box.h - 4}, text, on ? bright : hot ? c.t.text : c.t.dim, {10, on}, Align::center);
        if (on) c.fill({box.x + 6, box.y + box.h - 3, box.w - 12, 3}, bright);
    } else {
        // Those behind are lower and darker, and end at the line. The one in front has the page's colour and covers the line.
        const Box b = on ? box : Box{box.x, box.y + 4, box.w, box.h - 6};
        const uint32_t face = on ? c.t.window : hot ? c.t.button : c.t.field, edge = c.t.light;
        c.fill({b.x + 2, b.y, b.w - 4, 1}, on ? bright : edge);      // the corners are cut a little
        c.fill({b.x + 1, b.y + 1, b.w - 2, 1}, edge);
        c.fill({b.x, b.y + 2, b.w, b.h - 2}, edge);
        c.fill({b.x + 2, b.y + 1, b.w - 4, b.h - 1}, face);
        if (on) c.fill({b.x + 2, b.y + 1, b.w - 4, 3}, bright);
        c.text({b.x + 4, b.y + 2, b.w - 8, b.h - 3}, text, on || hot ? c.t.text : c.t.dim, {10, on}, Align::center);
    }
    if (focused) c.outline(box.inset(4), c.t.accent2);
}
bool Button::key(int k) {
    if (k != VK_SPACE && k != VK_RETURN) return false;
    if (click) click();
    return true;
}

void Check::paint(Canvas& c, bool focused) {
    const Box b{box.x, box.y + (box.h - 16) / 2, 16, 16};
    c.sunken(b, c.t.field);
    if (on) c.fill(b.inset(3), c.t.accent);
    const Box words{box.x + 22, box.y, box.w - 22, box.h};
    c.text(words, text, !enabled ? 0x8a8a8a : hot ? c.t.accent2 : c.t.text);
    if (focused) c.outline({b.x - 2, b.y - 2, b.w + 4, b.h + 4}, c.t.accent2);
}
bool Check::key(int k) {
    if (k != VK_SPACE) return false;
    if (change) change(!on);
    return true;
}

Box Slider::track() const { return {box.x + label_width + 6, box.y, box.w - label_width - value_width - 12, box.h}; }
void Slider::paint(Canvas& c, bool focused) {
    if (!text.empty()) c.text({box.x, box.y, label_width, box.h}, text, enabled ? c.t.text : c.t.dim);
    const Box tr = track();
    const float at = max > min ? (value - min) / (max - min) : 0;
    const Box groove{tr.x, tr.y + tr.h / 2 - 3, tr.w, 6};
    c.fill(groove, c.t.field);
    c.fill_part(groove, 0, at, enabled ? c.t.select : c.t.button);
    c.outline(groove, c.t.shadow);
    const Box knob{tr.x + int(float(tr.w - 12) * at), tr.y + tr.h / 2 - 9, 12, 18};
    c.raised(knob, hot && enabled ? c.t.light : c.t.button_hot);
    if (focused) c.outline({knob.x - 2, knob.y - 2, knob.w + 4, knob.h + 4}, c.t.accent2);
    if (value_width) c.text({box.x + box.w - value_width, box.y, value_width, box.h}, show ? show(value) : std::to_string(int(std::lround(value))),
                            c.t.dim, {}, Align::right);
}
void Slider::set(float v) {
    v = std::clamp(min + std::round((v - min) / step) * step, min, max);
    if (v == value) return;
    value = v;
    if (change) change(v);
}
void Slider::press(int x, int y) { drag(x, y); }
void Slider::drag(int x, int) {
    const Box tr = track();
    set(min + (max - min) * float(x - tr.x - 6) / float(std::max(1, tr.w - 12)));
}
Box RangeSlider::track() const { return {box.x + label_width + 6 + 30, box.y, box.w - label_width - value_width - 12 - 66, box.h}; }
int RangeSlider::x_of(float v) const {
    const Box tr = track();
    return tr.x + 6 + int(std::lround(float(tr.w - 12) * (v - min) / (max - min)));
}
void RangeSlider::paint(Canvas& c, bool focused) {
    c.text({box.x, box.y, label_width, box.h}, text, enabled ? c.t.text : c.t.dim);
    const Box tr = track();
    const Box groove{tr.x, tr.y + tr.h / 2 - 3, tr.w, 6};
    const float whole = float(std::max(1, tr.w));
    c.fill(groove, c.t.field);
    c.fill_part(groove, float(x_of(low) - tr.x) / whole, float(x_of(high) - tr.x) / whole, enabled ? c.t.select : c.t.button);
    c.outline(groove, c.t.shadow);
    for (const float v : {low, high}) {
        const Box knob{x_of(v) - 6, tr.y + tr.h / 2 - 9, 12, 18};
        c.raised(knob, hot && enabled ? c.t.light : c.t.button_hot);
        if (focused && (v == high) == upper_) c.outline({knob.x - 2, knob.y - 2, knob.w + 4, knob.h + 4}, c.t.accent2);
    }
    const auto name = [&](float v) { return show ? show(v) : std::to_string(int(std::lround(v))); };
    c.text({tr.x - 32, box.y, 28, box.h}, name(low), c.t.dim);
    c.text({tr.x + tr.w + 6, box.y, 30, box.h}, name(high), c.t.dim);
    c.text({box.x + box.w - value_width, box.y, value_width, box.h}, now, c.t.dim, {}, Align::right);
}
void RangeSlider::set(float a, float b) {
    if (a == low && b == high) return;
    low = a;
    high = b;
    if (change) change(low, high);
}
void RangeSlider::move(float to) {
    to = std::round(to);
    if (upper_) set(low, std::clamp(to, low + LEAST, max));
    else set(std::clamp(to, min, high - LEAST), high);
}
void RangeSlider::press(int x, int y) {
    upper_ = 2 * x > x_of(low) + x_of(high);     // the nearer one
    drag(x, y);
}
void RangeSlider::drag(int x, int) {
    const Box tr = track();
    move(min + (max - min) * float(x - tr.x - 6) / float(std::max(1, tr.w - 12)));
}
bool RangeSlider::key(int k) {
    const float now_at = upper_ ? high : low;
    switch (k) {
        case VK_LEFT: case VK_DOWN: move(now_at - 1); return true;
        case VK_RIGHT: case VK_UP: move(now_at + 1); return true;
        case VK_SPACE: upper_ = !upper_; return true;
        case VK_HOME: set(home_low, home_high); return true;
    }
    return false;
}
bool Slider::key(int k) {
    const float big = std::max(step, (max - min) / 10);
    switch (k) {
        case VK_LEFT: case VK_DOWN: set(value - step); return true;
        case VK_RIGHT: case VK_UP: set(value + step); return true;
        case VK_PRIOR: set(value + big); return true;
        case VK_NEXT: set(value - big); return true;
        case VK_HOME: set(home); return true;
    }
    return false;
}

void Drop::paint(Canvas& c, bool focused) {
    c.sunken(box, enabled && hot ? c.t.button : c.t.field);
    std::string s = empty;
    for (auto& i : items) if (i.id == id) s = i.text;
    c.text({box.x + 8, box.y, box.w - 30, box.h}, s, enabled ? c.t.text : c.t.dim);
    c.arrow_down(box.x + box.w - 14, box.y + box.h / 2, enabled ? c.t.accent : c.t.dim);
    if (focused) c.focus(box);
}
bool Drop::key(int k) {
    if (k == VK_SPACE || k == VK_RETURN || k == VK_F4) { if (open) open(*this); return true; }
    if (k == VK_UP) { move(-1); return true; }
    if (k == VK_DOWN) { move(1); return true; }
    return false;
}
void Drop::move(int by) {
    const auto it = std::find_if(items.begin(), items.end(), [&](auto& i) { return i.id == id; });
    const int at = it == items.end() ? (by > 0 ? -1 : int(items.size())) : int(it - items.begin());
    const int to = at + by;
    if (to >= 0 && to < int(items.size()) && choose) choose(items[size_t(to)].id);
}

void Field::paint(Canvas& c, bool) {
    c.sunken(box, c.t.field);
    c.text({box.x + 8, box.y, box.w - 14, box.h}, narrow(text) + "|", c.t.text);
}
bool Field::key(int k) {
    if (k == VK_RETURN) { if (done) done(); return true; }
    if (k == VK_ESCAPE) { if (cancel) cancel(); return true; }
    if (k != VK_BACK) return false;
    if (!text.empty()) {
        const bool pair = text.size() > 1 && text.back() >= 0xDC00 && text.back() <= 0xDFFF;
        text.resize(text.size() - (pair ? 2 : 1));
    }
    return true;
}
bool Field::type(wchar_t c) {
    if (c < 32 || c == 127 || text.size() >= longest || (c == L' ' && text.empty())) return false;
    text += c;
    return true;
}

void Meter::paint(Canvas& c, bool) {
    c.sunken(box, c.t.field);
    const Box in = box.inset(3);
    const float at = std::clamp((db + 60) / 60, 0.0f, 1.0f);
    const uint32_t good = c.t.bevel ? c.t.accent : c.t.accent2;
    c.fill_part(in, 0, std::min(at, 0.9f), good);
    if (at > 0.9f) c.fill_part(in, 0.9f, at, c.t.danger);        // above -6 dB
}
