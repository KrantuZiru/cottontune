// Drawn controls. Sizes and positions are in 96-dpi units; Canvas scales them for the monitor.
#pragma once
#include <windows.h>
#include <functional>
#include <memory>
#include <utility>
#include <string>
#include <vector>
#include "app/theme.h"

std::wstring widen(const std::string& utf8);
std::string narrow(const std::wstring&);

struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    bool has(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    Box inset(int d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
};

enum class Align { left, center, right };
inline constexpr int DETAIL_MARGIN = 6;      // beside the smaller text on a button
struct Type { int points = 10; bool bold = false; };

class Canvas {
public:
    Canvas(HDC, float scale, const Theme&, bool segoe);
    ~Canvas();
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    void fill(Box, uint32_t rgb);
    void fill_part(Box, float from, float to, uint32_t rgb);     // from..to are shares of the width
    void gradient(Box, uint32_t left, uint32_t right);
    void raised(Box, uint32_t face);
    void sunken(Box, uint32_t face);
    void outline(Box, uint32_t rgb);
    void focus(Box);
    void arrow_down(int cx, int cy, uint32_t rgb);
    void text(Box, const std::string&, uint32_t rgb, Type = {}, Align = Align::left, bool wrap = false);
    void curve(const std::vector<std::pair<float, float>>&, int width, uint32_t rgb);
    void picture(Box, HBITMAP);                                  // stretched to fill the box
    void clip(Box);                                              // draw only inside this, and inside earlier clips
    void unclip();                                               // undoes the last clip
    int text_width(const std::string&, Type = {});
    int text_height(const std::string&, int width, Type = {});
    const Theme& t;
private:
    RECT px(Box) const;
    HFONT font(Type);
    void edges(RECT&, uint32_t top_left, uint32_t bottom_right);
    void ink(RECT, uint32_t rgb);                                // one filled rectangle, in pixels
    HDC dc_;
    float s_;
    bool segoe_;
    // When drawing into plain memory, rectangles are written straight to it. Going through Windows takes many times as long.
    uint32_t* top_ = nullptr;                                    // the first pixel of the top row
    long row_ = 0;                                               // from one row to the next
    POINT origin_{};
    std::vector<RECT> clips_;                                    // pixels of the bitmap; the last one counts
    bool waiting_ = true;                                        // Windows may still have drawing to finish
};

struct Control {
    virtual ~Control() = default;
    Box box;
    bool visible = true, enabled = true, hot = false;
    std::string hint;                                            // shown in the status line when pointed at
    virtual bool takes_focus() const { return false; }
    virtual void paint(Canvas&, bool focused) = 0;
    virtual void press(int, int) {}                              // mouse down, positions as in box
    virtual void drag(int, int) {}
    virtual void release(int, int) {}
    virtual void cancel() {}                                     // let go without doing anything
    virtual bool key(int) { return false; }                      // true if used
    virtual bool type(wchar_t) { return false; }
};

struct Label : Control {
    std::string text;
    Type type;
    Align align = Align::left;
    enum Tone { normal, dim, accent, title } tone = normal;
    bool wrap = false;
    void paint(Canvas&, bool) override;
};

struct ArtCard : Control {                   // on a white card, as large as fits
    explicit ArtCard(int resource);
    ~ArtCard() override { if (bitmap) DeleteObject(bitmap); }
    ArtCard(const ArtCard&) = delete;
    ArtCard& operator=(const ArtCard&) = delete;
    HBITMAP bitmap = nullptr;
    int wide = 0, high = 0;
    void paint(Canvas&, bool) override;
};

struct TitleStrip : Control {
    std::string left;
    void paint(Canvas&, bool) override;
};

struct Button : Control {
    std::string text;
    std::string detail;               // smaller, below the text
    bool on = false;                  // lit, for buttons that stay pressed
    bool danger = false;              // lit in red
    bool down = false;
    std::function<void()> click;
    bool takes_focus() const override { return true; }
    void paint(Canvas&, bool) override;
    void press(int, int) override { down = true; }
    void drag(int x, int y) override { down = box.has(x, y); }
    void cancel() override { down = false; }
    void release(int, int) override { if (std::exchange(down, false) && click) click(); }
    bool key(int) override;
};

struct Tab : Button {                     // joined to the page below it when it is on
    bool inner = false;               // of the tabs inside a page: words with a line below
    void paint(Canvas&, bool) override;
};

struct Check : Control {
    std::string text;
    bool on = false, down = false;
    std::function<void(bool)> change;
    bool takes_focus() const override { return true; }
    void paint(Canvas&, bool) override;
    void press(int, int) override { down = true; }
    void drag(int x, int y) override { down = box.has(x, y); }
    void cancel() override { down = false; }
    void release(int, int) override { if (std::exchange(down, false) && change) change(!on); }
    bool key(int) override;
};

struct Slider : Control {
    std::string text;                 // name on the left; empty for none
    int label_width = 0, value_width = 56;
    float min = 0, max = 100, value = 0, step = 1, home = 0;     // double-click or Home goes to `home`
    std::function<std::string(float)> show;
    std::function<void(float)> change;
    bool takes_focus() const override { return true; }
    void paint(Canvas&, bool) override;
    void press(int, int) override;
    void drag(int, int) override;
    bool key(int) override;
    void set(float);
private:
    Box track() const;
};

struct RangeSlider : Control {        // two handles, for a lowest and a highest value
    std::string text, now;            // now: shown at the right
    int label_width = 46, value_width = 64;
    float min = 0, max = 100, low = 0, high = 100, home_low = 0, home_high = 100;
    static constexpr float LEAST = 7; // between the two
    std::function<std::string(float)> show;
    std::function<void(float, float)> change;
    bool takes_focus() const override { return true; }
    void paint(Canvas&, bool) override;
    void press(int, int) override;
    void drag(int, int) override;
    bool key(int) override;           // arrows move one handle, Space takes the other
    int x_of(float) const;            // the middle of a handle at this value
    void set(float low, float high);
private:
    Box track() const;
    void move(float);
    bool upper_ = false;              // the handle being moved
};

struct Drop : Control {
    struct Item { std::string id, text; };
    std::vector<Item> items;
    std::string id;                   // chosen now
    std::string empty = "None";
    std::function<void(const std::string&)> choose;
    std::function<void(Drop&)> open;  // the window shows the list
    bool takes_focus() const override { return true; }
    void paint(Canvas&, bool) override;
    void press(int, int) override { if (open) open(*this); }
    bool key(int) override;
    void move(int by);
};

struct Field : Control {              // one line of typing
    std::wstring text;
    size_t longest = 40;
    std::function<void()> done, cancel;
    bool takes_focus() const override { return true; }
    void paint(Canvas&, bool) override;
    bool key(int) override;
    bool type(wchar_t) override;
};

struct Meter : Control {
    float db = -100;
    void paint(Canvas&, bool) override;
};
