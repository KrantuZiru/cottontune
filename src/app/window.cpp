#include "app/window.h"
#include "app/chime.h"
#include "app/help.h"
#include "app/pace.h"
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <objbase.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <thread>

namespace {
constexpr UINT VOICE_PICKED = WM_APP + 1;     // lParam: the file, or null
double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// The window's picture, finished and kept in memory. Showing it again costs next to nothing.
struct Sheet {
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bmp = nullptr;
    HGDIOBJ first = nullptr;
    int w = 0, h = 0;
    ~Sheet() { drop(); DeleteDC(dc); }
    void drop() {
        if (bmp) { SelectObject(dc, first); DeleteObject(bmp); }
        bmp = nullptr;
        w = h = 0;
    }
    bool size(int width, int height) {        // false: there is no room for it
        if (bmp && width == w && height == h) return true;
        drop();
        BITMAPINFO b{};
        b.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr;
        bmp = CreateDIBSection(dc, &b, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bmp) return false;
        first = SelectObject(dc, bmp);
        w = width;
        h = height;
        return true;
    }
};
struct Host {
    AppModel& model;
    View view;
    HWND hwnd = nullptr;
    float scale = 1;
    int scroll = 0;                 // device pixels
    bool tracking = false;
    std::filesystem::path log;      // for checking on real devices: delay and dropouts every 5 seconds
    int ticks = 0;
    Drop* list = nullptr;           // the drop-down that is open

    std::thread picker;             // the file window runs here, so the meters and sound settings carry on
    bool picking = false;

    Sheet sheet;
    Pace pace;
    Beat beat;
    std::vector<Box> stale;         // parts of the picture that are out of date
    bool all_stale = true;

    explicit Host(AppModel& m) : model(m), view(m) {}
    ~Host() { if (picker.joinable()) picker.join(); }

    // ---- what the settings ask of the window itself ----
    enum { MUTE_KEY = 1, BYPASS_KEY };
    bool on_top = false, shortcuts = false;
    std::string title;
    void follow() {
        const Settings& s = model.settings();
        if (std::exchange(on_top, s.on_top) != s.on_top)
            SetWindowPos(hwnd, on_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (std::exchange(shortcuts, s.shortcuts) != s.shortcuts) {
            if (!shortcuts) drop_shortcuts();
            else {
                std::string taken;
                if (!RegisterHotKey(hwnd, MUTE_KEY, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'M')) taken = "Ctrl+Alt+M";
                if (!RegisterHotKey(hwnd, BYPASS_KEY, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'B')) taken += taken.empty() ? "Ctrl+Alt+B" : " and Ctrl+Alt+B";
                if (!taken.empty()) model.refuse_shortcut(taken);
            }
        }
        if (const std::string t = model.title(); t != title) SetWindowTextW(hwnd, widen(title = t).c_str());
    }
    void drop_shortcuts() { UnregisterHotKey(hwnd, MUTE_KEY); UnregisterHotKey(hwnd, BYPASS_KEY); }
    void shortcut(WPARAM which) {
        static const auto up = chime(660, 880), down = chime(880, 660), low = chime(440, 440), high = chime(880, 880);
        if (which == MUTE_KEY) model.set_mute(!model.muted());
        else model.set_bypass(!model.settings().bypass);
        const auto& sound = which == MUTE_KEY ? (model.muted() ? down : up) : model.settings().bypass ? low : high;
        if (play_chimes) PlaySoundW(reinterpret_cast<LPCWSTR>(sound.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
        refresh();
    }
    void remember_place() {
        RECT r;
        if (IsIconic(hwnd) || IsZoomed(hwnd) || snapped() || !GetWindowRect(hwnd, &r)) return;
        model.set_place(int(r.left), int(r.top));
    }

    void pick_voice() {
        if (std::exchange(picking, true)) return;
        if (picker.joinable()) picker.join();
        std::wstring folder;                                       // where the last voice came from
        if (!model.settings().voices.empty()) folder = std::filesystem::path(widen(model.settings().voices.back().path)).parent_path().wstring();
        picker = std::thread([owner = hwnd, folder] {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            std::wstring file(4096, 0);
            OPENFILENAMEW o{};
            o.lStructSize = sizeof o;
            o.hwndOwner = owner;
            o.lpstrFilter = L"RVC or HSVC voice (*.pth)\0*.pth\0";
            o.lpstrFile = file.data();
            o.nMaxFile = DWORD(file.size());
            o.lpstrInitialDir = folder.empty() ? nullptr : folder.c_str();
            o.lpstrTitle = L"Load a voice";
            o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_EXPLORER;
            std::unique_ptr<std::filesystem::path> picked;
            if (GetOpenFileNameW(&o)) picked = std::make_unique<std::filesystem::path>(file.c_str());
            if (SUCCEEDED(com)) CoUninitialize();
            if (PostMessageW(owner, VOICE_PICKED, 0, LPARAM(picked.get()))) picked.release();
        });
    }
    int px(int v) const { return int(std::lround(float(v) * scale)); }
    int unit_x(LPARAM l) const { return int(std::floor(float(GET_X_LPARAM(l)) / scale)); }
    int unit_y(LPARAM l) const { return int(std::floor(float(GET_Y_LPARAM(l) + scroll) / scale)); }

    float monitor() const { return float(GetDpiForWindow(hwnd)) / 96; }
    DWORD plain_style() const { return DWORD(GetWindowLongPtrW(hwnd, GWL_STYLE)) & ~WS_VSCROLL; }
    SIZE borders() const {          // what the window has around its contents, without a scroll bar
        RECT r{0, 0, 0, 0};
        AdjustWindowRectExForDpi(&r, plain_style(), FALSE, 0, GetDpiForWindow(hwnd));
        return {r.right - r.left, r.bottom - r.top};
    }
    // The window's size was set from outside: sizes the contents to it.
    void fill_window() {
        RECT r;
        GetWindowRect(hwnd, &r);
        const SIZE b = borders();
        const int w = int(r.right - r.left - b.cx), h = int(r.bottom - r.top - b.cy);
        if (w > 0 && h > 0) use(fill(w, h, view.needs(), monitor()), w, h);
    }
    void use(Fit f, int w, int h) {                 // w x h: room for the contents, in pixels
        scale = f.scale;
        view.arrange(f.width, f.columns);
        if (px(view.height()) > h + 2) {            // as small as it gets, and still too tall: a scroll bar
            view.arrange(std::max(View::WIDTH, int(float(w - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(hwnd))) / scale)), f.columns);
        }
        const int all = px(view.height());
        scrolls = all > h + 2;
        SCROLLINFO si{sizeof si, SIF_RANGE | SIF_PAGE | SIF_POS, 0, std::max(all, 1) - 1, UINT(all > h + 2 ? h : all + 3), 0, 0};
        scroll = std::clamp(scroll, 0, all > h + 2 ? all - h : 0);
        si.nPos = scroll;
        setting = true;                             // the scroll bar changes the size inside, which is not news
        SetScrollInfo(hwnd, SB_VERT, &si, TRUE);
        setting = false;
        redraw();
    }
    void redraw() { all_stale = true; draw(); }
    // Brings the picture up to date, but not more often than the pace allows. The timer picks up what is left.
    void draw(bool now = false) {
        if ((!all_stale && stale.empty()) || IsIconic(hwnd)) return;
        if (!pace.ready(now_ms()) && !now) return;
        RECT r;
        GetClientRect(hwnd, &r);
        if (r.right <= 0 || r.bottom <= 0) return;
        if (r.right != sheet.w || r.bottom != sheet.h) all_stale = true;
        if (!sheet.size(int(r.right), int(r.bottom))) return;
        SetViewportOrgEx(sheet.dc, 0, -scroll, nullptr);
        if (all_stale) {
            const int y = int(std::floor(float(scroll) / scale));
            view.paint(sheet.dc, scale, Box{0, y, int(std::ceil(float(r.right) / scale)) + 1, int(std::ceil(float(r.bottom) / scale)) + 2});
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        else for (const Box& b : stale) {
            view.paint(sheet.dc, scale, b);
            const RECT p{px(b.x) - 1, px(b.y) - scroll - 1, px(b.x + b.w) + 1, px(b.y + b.h) - scroll + 1};
            InvalidateRect(hwnd, &p, FALSE);
        }
        SetViewportOrgEx(sheet.dc, 0, 0, nullptr);
        GdiFlush();
        stale.clear();
        all_stale = false;
    }
    void fit() {                    // sizes the window to its contents, whatever the monitor
        if (IsIconic(hwnd)) return;
        if (IsZoomed(hwnd) || snapped()) { fill_window(); return; }
        MONITORINFO mi{sizeof mi, {}, {}, 0};
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        const RECT room = mi.rcWork;
        const SIZE b = borders();
        const int most_w = int(room.right - room.left - b.cx), most_h = int(room.bottom - room.top - b.cy);
        const Settings& s = model.settings();
        const Fit f = within(most_w, most_h, view.needs(), monitor(), {s.columns, s.zoom * monitor(), s.width});
        scale = f.scale;
        view.arrange(f.width, f.columns);
        const int w = std::min(most_w, px(f.width)), h = std::min(most_h, px(view.height()));
        RECT now;
        GetWindowRect(hwnd, &now);
        const int full_w = w + int(b.cx), full_h = h + int(b.cy);
        const int x = std::clamp(int(now.left), int(room.left) - 8, std::max(int(room.left) - 8, int(room.right) - full_w + 8));    // Windows' borders are partly invisible
        const int y = std::clamp(int(now.top), int(room.top), std::max(int(room.top), int(room.bottom) - full_h));
        setting = true;
        SetWindowPos(hwnd, nullptr, x, y, full_w, full_h, SWP_NOZORDER | SWP_NOACTIVATE);
        setting = false;
        use(f, w, h);
    }
    int shown_as = 0;               // which drawer was open
    bool scrolls = false;
    bool setting = false;           // we are changing the window's size ourselves
    bool ready = false;             // the window is on screen
    bool whole_screen = false;      // maximised
    bool moving = false;            // the user has hold of the window
    RECT held{};                    // and where it was then
    HMONITOR on = nullptr;
    bool snapped() const {
        static const auto arranged = reinterpret_cast<BOOL(WINAPI*)(HWND)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowArranged")));
        return arranged && arranged(hwnd);
    }
    void let_go() {
        moving = false;
        RECT r;
        GetWindowRect(hwnd, &r);
        const bool sized = r.right - r.left != held.right - held.left || r.bottom - r.top != held.bottom - held.top;
        const HMONITOR now = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        if (snapped()) fill_window();               // to half the screen, say: Windows decides the size
        else if (now != on) fit();                       // another monitor: back to the usual size, if there is room
        else if (sized && !IsZoomed(hwnd)) {
            model.set_size(scale / monitor(), view.width(), view.columns());
            if (!scrolls) fit();                    // no empty strip below
        }
        remember_place();
    }
    void note() {
        if (log.empty() || ++ticks % 150) return;
        const Status s = model.status();
        SYSTEMTIME t;
        GetLocalTime(&t);
        char line[320];
        std::snprintf(line, sizeof line, "%02d:%02d:%02d state %d  cable %.1f ms (reserve %.1f)  headset %.1f ms  dropouts %d (mic %d cable %d headset %d)  in %.0f  out %.0f  tune %d  low %d  voice %d late %d\n",
                      t.wHour, t.wMinute, t.wSecond, int(s.state), s.delay_ms, s.cable_reserve_ms, s.monitor_delay_ms, s.dropouts, s.mic_gaps, s.cable_gaps, s.headset_gaps, model.in_level(), model.out_level(),
                      int(model.values().at(P::tune_on)), int(model.settings().low_delay), int(model.voice_state()), model.late_chunks());
        std::ofstream(log, std::ios::app) << line << "    " << model.settings().sound << " | " << model.message() << "\n";
    }
    void refresh() {
        follow();
        if (IsIconic(hwnd)) return;                 // nobody can see it
        const int before = std::exchange(shown_as, view.shape());
        if (view.sync()) {
            if (shown_as != before) fit();
            for (const Box& b : view.changed()) {
                if (b.w > view.width()) all_stale = true;
                else if (std::none_of(stale.begin(), stale.end(), [&](auto& x) { return x.x == b.x && x.y == b.y && x.w == b.w && x.h == b.h; })) stale.push_back(b);
            }
        }
        draw();
    }
    void scroll_to(int y) {
        SCROLLINFO si{sizeof si, SIF_ALL, 0, 0, 0, 0, 0};
        GetScrollInfo(hwnd, SB_VERT, &si);
        scroll = std::clamp(y, 0, std::max(0, si.nMax + 1 - int(si.nPage)));
        si.fMask = SIF_POS;
        si.nPos = scroll;
        SetScrollInfo(hwnd, SB_VERT, &si, TRUE);
        redraw();
    }
    void paint() {                  // shows the finished picture
        PAINTSTRUCT ps;
        const HDC dc = BeginPaint(hwnd, &ps);
        const RECT& p = ps.rcPaint;
        BitBlt(dc, int(p.left), int(p.top), int(p.right - p.left), int(p.bottom - p.top), sheet.dc, int(p.left), int(p.top), SRCCOPY);
        const uint32_t back = view.theme().window;                    // while it grows, the picture is a moment behind
        SetDCBrushColor(dc, RGB(back >> 16 & 255, back >> 8 & 255, back & 255));
        const RECT right{sheet.w, 0, p.right, p.bottom}, below{0, sheet.h, p.right, p.bottom};
        for (const RECT& r : {right, below}) if (r.left < r.right && r.top < r.bottom) FillRect(dc, &r, HBRUSH(GetStockObject(DC_BRUSH)));
        EndPaint(hwnd, &ps);
    }

    // Drop-down lists are ordinary Windows menus drawn in the app's colours, so keys and screen edges just work.
    void show_list(Drop& d) {
        if (d.items.empty()) return;
        const HMENU menu = CreatePopupMenu();
        for (size_t i = 0; i < d.items.size(); ++i) AppendMenuW(menu, MF_OWNERDRAW, i + 1, LPCWSTR(i));
        const HBRUSH back = CreateSolidBrush(RGB(view.theme().field >> 16, view.theme().field >> 8 & 255, view.theme().field & 255));
        MENUINFO mi{sizeof mi, MIM_BACKGROUND, 0, 0, back, 0, 0};
        SetMenuInfo(menu, &mi);
        POINT p{px(d.box.x), px(d.box.y + d.box.h) - scroll};
        ClientToScreen(hwnd, &p);
        list = &d;
        const std::vector<Drop::Item> items = d.items;      // the lists refresh while the menu is open
        listed = &items;
        const int pick = int(TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN, int(p.x), int(p.y), hwnd, nullptr));
        listed = nullptr;
        list = nullptr;
        DestroyMenu(menu);
        DeleteObject(back);
        view.mouse_cancel();
        if (pick > 0 && d.choose) d.choose(items[size_t(pick - 1)].id);
        refresh();
    }
    const std::vector<Drop::Item>* listed = nullptr;
    void measure(MEASUREITEMSTRUCT& m) {
        const HDC dc = GetDC(hwnd);
        int w = list ? list->box.w - 24 : 100;
        if (listed) { Canvas c(dc, scale, view.theme(), model.settings().segoe); w = std::max(w, c.text_width((*listed)[m.itemData].text) + 12); }
        ReleaseDC(hwnd, dc);
        m.itemWidth = UINT(px(w));
        m.itemHeight = UINT(px(26));
    }
    void draw(const DRAWITEMSTRUCT& d) {
        if (!listed) return;
        const Theme& t = view.theme();
        const bool lit = d.itemState & ODS_SELECTED;
        const auto& item = (*listed)[d.itemData];
        const int saved = SaveDC(d.hDC);
        SetViewportOrgEx(d.hDC, int(d.rcItem.left), int(d.rcItem.top), nullptr);
        {
            Canvas c(d.hDC, scale, t, model.settings().segoe);
            const Box b{0, 0, int(float(d.rcItem.right - d.rcItem.left) / scale) + 1, 26};
            c.fill(b, lit ? t.select : t.field);
            c.text({12, 0, b.w - 16, 26}, item.text, !lit && list && item.id == list->id ? (t.bevel ? t.accent : t.accent2) : t.text);
        }
        RestoreDC(d.hDC, saved);
    }

    void paste() {
        if (!OpenClipboard(hwnd)) return;
        if (const HANDLE h = GetClipboardData(CF_UNICODETEXT))
            if (const auto* s = static_cast<const wchar_t*>(GlobalLock(h))) {
                for (size_t i = 0; i < 40 && s[i]; ++i) view.type(s[i]);
                GlobalUnlock(h);
            }
        CloseClipboard();
    }

    LRESULT handle(UINT msg, WPARAM w, LPARAM l) {
        switch (msg) {
            case WM_PAINT: paint(); return 0;
            case WM_ERASEBKGND: return 1;
            case VOICE_PICKED: {
                const std::unique_ptr<std::filesystem::path> file(reinterpret_cast<std::filesystem::path*>(l));
                picking = false;
                if (file) model.load_voice(*file);
                refresh();
                return 0;
            }
            case WM_TIMER: {
                const int ticks_due = beat.due(now_ms());
                for (int i = 0; i < ticks_due; ++i) { model.tick(); note(); }
                if (ticks_due) refresh(); else draw();
                return 0;
            }
            case WM_LBUTTONDOWN: SetFocus(hwnd); SetCapture(hwnd); view.mouse_down(unit_x(l), unit_y(l)); refresh(); return 0;
            case WM_LBUTTONDBLCLK: SetCapture(hwnd); view.double_click(unit_x(l), unit_y(l)); refresh(); return 0;
            case WM_LBUTTONUP: view.mouse_up(unit_x(l), unit_y(l)); ReleaseCapture(); refresh(); return 0;
            case WM_CAPTURECHANGED: if (HWND(l) != hwnd) view.mouse_cancel(); return 0;
            case WM_MOUSEMOVE:
                if (!tracking) { TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd, 0}; tracking = TrackMouseEvent(&t); }
                view.mouse_move(unit_x(l), unit_y(l));
                refresh();
                return 0;
            case WM_MOUSELEAVE: tracking = false; view.mouse_leave(); refresh(); return 0;
            case WM_MOUSEWHEEL: scroll_to(scroll - GET_WHEEL_DELTA_WPARAM(w) * px(60) / WHEEL_DELTA); return 0;
            case WM_VSCROLL: {
                SCROLLINFO si{sizeof si, SIF_ALL, 0, 0, 0, 0, 0};
                GetScrollInfo(hwnd, SB_VERT, &si);
                switch (LOWORD(w)) {
                    case SB_LINEUP: scroll_to(scroll - px(30)); break;
                    case SB_LINEDOWN: scroll_to(scroll + px(30)); break;
                    case SB_PAGEUP: scroll_to(scroll - int(si.nPage)); break;
                    case SB_PAGEDOWN: scroll_to(scroll + int(si.nPage)); break;
                    case SB_THUMBTRACK: case SB_THUMBPOSITION: scroll_to(si.nTrackPos); break;
                }
                return 0;
            }
            case WM_KEYDOWN:                                       // Alt and F10 combinations stay with Windows
                if ((l & 1 << 30) && (w == VK_SPACE || w == VK_RETURN)) return 0;     // held down: once is enough
                if (view.key(int(w), GetKeyState(VK_SHIFT) < 0)) {
                    if (const Control* f = view.focused()) {         // keep the focused control in sight
                        RECT r;
                        GetClientRect(hwnd, &r);
                        if (px(f->box.y) < scroll) scroll_to(px(f->box.y - 10));
                        else if (px(f->box.y + f->box.h) > scroll + r.bottom) scroll_to(px(f->box.y + f->box.h + 10) - int(r.bottom));
                    }
                    refresh();
                    return 0;
                }
                break;
            case WM_CHAR:
                if (w == 22) paste();                               // Ctrl+V
                else view.type(wchar_t(w));
                refresh();
                return 0;
            case WM_MEASUREITEM: measure(*reinterpret_cast<MEASUREITEMSTRUCT*>(l)); return TRUE;
            case WM_DRAWITEM: draw(*reinterpret_cast<const DRAWITEMSTRUCT*>(l)); return TRUE;
            case WM_DPICHANGED: {
                const RECT* r = reinterpret_cast<const RECT*>(l);
                SetWindowPos(hwnd, nullptr, int(r->left), int(r->top), int(r->right - r->left), int(r->bottom - r->top), SWP_NOZORDER | SWP_NOACTIVATE);
                if (moving) fill_window(); else fit();             // while it is dragged, Windows decides where it is
                return 0;
            }
            case WM_SIZE:
                if (setting || !ready || w == SIZE_MINIMIZED) return 0;
                if (std::exchange(whole_screen, w == SIZE_MAXIMIZED) && !whole_screen) fit();     // panels may have opened meanwhile
                else fill_window();
                return 0;
            case WM_ENTERSIZEMOVE:
                moving = true;
                GetWindowRect(hwnd, &held);
                on = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                return 0;
            case WM_EXITSIZEMOVE: let_go(); return 0;
            case WM_DISPLAYCHANGE: fit(); return 0;
            case WM_GETMINMAXINFO: {
                const float least = SMALLEST * monitor();
                const SIZE b = borders();
                auto* m = reinterpret_cast<MINMAXINFO*>(l);
                m->ptMinTrackSize = {LONG(std::ceil(float(View::WIDTH) * least)) + b.cx + GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(hwnd)), LONG(300 * least) + b.cy};
                return 0;
            }
            case WM_HOTKEY: shortcut(w); return 0;
            case WM_CLOSE: remember_place(); break;
            case WM_DESTROY: drop_shortcuts(); KillTimer(hwnd, 1); PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(hwnd, msg, w, l);
    }
    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* me = reinterpret_cast<Host*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            me = static_cast<Host*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            me->hwnd = h;
            SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(me));
        }
        return me ? me->handle(msg, w, l) : DefWindowProcW(h, msg, w, l);
    }
};
}

// The help page: a plain window with text that can be scrolled, selected and copied.
namespace {
struct Help {
    HWND hwnd = nullptr, text = nullptr;
    HFONT font = nullptr;
    HBRUSH back = nullptr;
    Theme theme = KRANTU;

    static COLORREF rgb(uint32_t c) { return RGB(c >> 16, c >> 8 & 255, c & 255); }
    void close() { if (hwnd) DestroyWindow(hwnd); }
    void fill(int w, int h) {                              // text over the whole window, with a margin inside
        MoveWindow(text, 0, 0, w, h, TRUE);
        const int edge = MulDiv(14, int(GetDpiForWindow(hwnd)), 96);
        RECT r;
        GetClientRect(text, &r);
        r.left += edge; r.right -= edge; r.top += edge / 2; r.bottom -= edge / 2;
        SendMessageW(text, EM_SETRECT, 0, LPARAM(&r));
    }
    void open(HWND owner, const Theme& t, bool segoe) {
        close();
        theme = t;
        const int dpi = int(GetDpiForWindow(owner));
        RECT r;
        GetWindowRect(owner, &r);
        MONITORINFO mi{sizeof mi, {}, {}, 0};
        GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi);
        const int w = MulDiv(560, dpi, 96), h = std::min(MulDiv(620, dpi, 96), int(mi.rcWork.bottom - mi.rcWork.top));
        const int x = std::clamp(int(r.left) + MulDiv(40, dpi, 96), int(mi.rcWork.left), std::max(int(mi.rcWork.left), int(mi.rcWork.right) - w));
        const int y = std::clamp(int(r.top) + MulDiv(40, dpi, 96), int(mi.rcWork.top), std::max(int(mi.rcWork.top), int(mi.rcWork.bottom) - h));
        const HINSTANCE inst = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = proc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
        wc.lpszClassName = L"CottontoneHelp";
        RegisterClassExW(&wc);
        back = CreateSolidBrush(rgb(theme.field));
        font = CreateFontW(-MulDiv(segoe ? 10 : 11, dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, segoe ? L"Segoe UI" : L"Microsoft Sans Serif");
        hwnd = CreateWindowExW(0, wc.lpszClassName, L"Cottontone help", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME, x, y, w, h, owner, nullptr, inst, this);
        if (!hwnd) return;
        const BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd, 20, &dark, sizeof dark);
        std::wstring s;
        for (wchar_t c : widen(help_text())) { if (c == L'\n') s += L'\r'; s += c; }
        text = CreateWindowExW(0, L"EDIT", s.c_str(), WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY, 0, 0, 0, 0, hwnd, nullptr, inst, nullptr);
        SendMessageW(text, WM_SETFONT, WPARAM(font), FALSE);
        SetWindowTheme(text, L"DarkMode_Explorer", nullptr);              // dark scroll bar
        RECT c;
        GetClientRect(hwnd, &c);
        fill(int(c.right), int(c.bottom));
        ShowWindow(hwnd, SW_SHOW);
        SetFocus(text);
        SendMessageW(text, EM_SETSEL, 0, 0);
    }
    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
        auto* me = reinterpret_cast<Help*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (me) switch (msg) {
            case WM_SIZE: if (me->text) me->fill(LOWORD(l), HIWORD(l)); return 0;
            case WM_CTLCOLORSTATIC:
                SetTextColor(HDC(w), rgb(me->theme.text));
                SetBkColor(HDC(w), rgb(me->theme.field));
                return LRESULT(me->back);
            case WM_DESTROY:
                DeleteObject(me->font);
                DeleteObject(me->back);
                me->hwnd = me->text = nullptr;
                return 0;
        }
        return DefWindowProcW(h, msg, w, l);
    }
};
}

int run_window(AppModel& model, const std::filesystem::path& log, bool minimised) {
    Help help;
    Host host(model);
    host.log = log;
    host.view.show_help = [&] { help.open(host.hwnd, host.view.theme(), model.settings().segoe); };
    host.view.show_list = [&](Drop& d) { host.show_list(d); };
    host.view.pick_voice = [&] { host.pick_voice(); };
    host.view.open_page = [&](const wchar_t* page) { ShellExecuteW(host.hwnd, L"open", page, nullptr, nullptr, SW_SHOWNORMAL); };
    const HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = Host::proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = WINDOW_CLASS;
    RegisterClassExW(&wc);
    const DWORD style = WS_OVERLAPPEDWINDOW;
    const Settings& s = model.settings();       // fit() brings it back if that monitor is gone
    const HWND h = CreateWindowExW(0, WINDOW_CLASS, L"Cottontone", style, s.placed ? s.x : CW_USEDEFAULT, s.placed ? s.y : CW_USEDEFAULT, 700, 500, nullptr, nullptr, inst, &host);
    if (!h) return 1;
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(h, 20 /* dark title bar */, &dark, sizeof dark);
    host.shown_as = host.view.shape();
    host.fit();
    host.draw(true);
    ShowWindow(h, minimised ? SW_SHOWMINNOACTIVE : SW_SHOWNORMAL);
    host.follow();                              // staying on top only sticks once it is shown
    host.ready = true;
    SetTimer(h, 1, 15, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (help.hwnd && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && (msg.hwnd == help.hwnd || msg.hwnd == help.text)) { help.close(); continue; }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

bool save_picture(View& view, float scale, const std::filesystem::path& file) {
    view.sync();
    const int w = int(std::lround(float(view.width()) * scale)), h = int(std::lround(float(view.height()) * scale));
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, h, 1, 32, BI_RGB, DWORD(w * h * 4), 0, 0, 0, 0};
    void* bits = nullptr;
    const HDC dc = CreateCompatibleDC(nullptr);
    const HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp) { DeleteDC(dc); return false; }
    const HGDIOBJ old = SelectObject(dc, bmp);
    view.paint(dc, scale);
    GdiFlush();
    BITMAPFILEHEADER fh{0x4D42, DWORD(sizeof fh + sizeof(BITMAPINFOHEADER) + size_t(w) * size_t(h) * 4), 0, 0, DWORD(sizeof fh + sizeof(BITMAPINFOHEADER))};
    std::ofstream o(file, std::ios::binary);
    o.write(reinterpret_cast<const char*>(&fh), sizeof fh);
    o.write(reinterpret_cast<const char*>(&bi.bmiHeader), sizeof bi.bmiHeader);
    o.write(static_cast<const char*>(bits), std::streamsize(w) * h * 4);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
    return bool(o);
}
