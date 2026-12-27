#include "app/pitch_view.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr uint32_t GREEN = 0x4ade80, YELLOW = 0xfacc15, RED = 0xf87171, PURPLE = 0xc084fc;     // as in Vocal Coach
uint32_t close_colour(float cents) { return std::abs(cents) <= 10 ? GREEN : std::abs(cents) <= 25 ? YELLOW : RED; }
float off_by(float midi) { return (midi - std::round(midi)) * 100; }
bool black_key(int n) { return 0b010101001010 >> (n % 12) & 1; }
std::string seconds(float s) {
    const int tenths = int(std::lround(s * 10));
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " s";
}
}

std::string note_name(int midi) {
    static const char* const NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return std::string(NAMES[midi % 12]) + std::to_string(midi / 12 - 1);
}
std::string how_close(float cents) {
    if (std::abs(cents) <= 5) return "In tune";
    return std::to_string(int(std::lround(std::abs(cents)))) + "\u00A2 " + (cents > 0 ? "sharp (too high)" : "flat (too low)");
}

void NoteBox::paint(Canvas& c, bool) {
    c.fill(this->box, c.t.panel);
    const Box box{this->box.x, this->box.y + std::max(0, (this->box.h - 184) / 2), this->box.w, 184};
    c.text({box.x + 4, box.y + 5, box.w - 8, 16}, title, c.t.dim, {9}, Align::center);
    constexpr int TOP = 16;                      // under the title
    const auto row = [&](int y, int h) { return Box{box.x + 6, box.y + TOP + y, box.w - 12, h}; };
    if (note.midi < 0) {
        c.text(row(14, 60), "-", c.t.dim, {34, true}, Align::center);
        c.text({box.x + 14, box.y + TOP + 84, box.w - 28, 60}, idle, c.t.dim, {}, Align::center, true);
        return;
    }
    const float cents = off_by(note.midi);
    const uint32_t ink = note.singing ? close_colour(cents) : c.t.dim;
    const std::string full = note_name(int(std::lround(note.midi)));
    const std::string name = full.substr(0, full.size() - 1), octave = full.substr(full.size() - 1);
    const Type big{34, true}, small{16, true};
    const int w = c.text_width(name, big), w2 = c.text_width(octave, small), x = box.x + (box.w - w - w2 - 3) / 2;
    c.text({x, box.y + TOP + 2, w + 4, 58}, name, ink, big);
    c.text({x + w + 3, box.y + TOP + 24, w2 + 4, 30}, octave, ink, small);
    c.text(row(60, 20), how_close(cents), ink, {10, true}, Align::center);

    const Box bar{box.x + 14, box.y + TOP + 88, box.w - 28, 14};      // -50 to +50 cents
    c.fill(bar, c.t.field);
    c.fill_part(bar, 0.25f, 0.75f, c.t.bevel ? 0x4f4a22 : 0x3d3a22);
    c.fill_part(bar, 0.40f, 0.60f, c.t.bevel ? 0x2f5c3f : 0x24513a);
    const int at = bar.x + int(std::lround(float(bar.w) * std::clamp((cents + 50) / 100, 0.0f, 1.0f)));
    c.fill({at - 2, bar.y - 5, 4, bar.h + 10}, ink);
    c.text({bar.x - 10, bar.y + 17, 40, 14}, "-50", c.t.dim, {8});
    c.text({bar.x, bar.y + 17, bar.w, 14}, "0", c.t.dim, {8}, Align::center);
    c.text({bar.x + bar.w - 30, bar.y + 17, 40, 14}, "+50", c.t.dim, {8}, Align::right);

    static const char* const WORDS[] = {"Hold a note...", "Rock steady", "Steady", "A bit shaky", "Wobbly", "Vibrato"};
    static constexpr uint32_t INKS[] = {0, GREEN, GREEN, YELLOW, RED, PURPLE};
    const bool known = note.kind != SungNote::waiting;
    c.text(row(122, 20), WORDS[note.kind], known && note.singing ? INKS[note.kind] : c.t.dim, {10, known}, Align::center);
    c.text(row(144, 18), "Held " + seconds(note.held) + "   Best " + seconds(note.best), c.t.dim, {9}, Align::center);
}

bool PitchGraph::empty() const { return std::none_of(trail.begin(), trail.end(), [](float m) { return m > 0; }); }

void PitchGraph::follow() {
    const auto usual = [](const std::vector<float>& t) {         // over the last 2.5 seconds; 0 = nothing
        std::vector<float> v;
        for (size_t i = t.size() - std::min<size_t>(t.size(), 250); i < t.size(); ++i) if (t[i] > 0) v.push_back(t[i]);
        if (v.empty()) return 0.0f;
        std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end());
        return v[v.size() / 2];
    };
    const float sung = usual(trail), heard = usual(tuned);
    if (sung <= 0 && heard <= 0) return;
    const float bottom = sung <= 0 ? heard : heard <= 0 ? sung : std::min(sung, heard), top = std::max(sung, heard);
    const float want = std::clamp((top - bottom) * 2, SPAN, 60.0f);           // a new voice can be far from the real one
    if (want > span + 0.5f || want < span - 4) resizing = true;
    if (std::abs(want - span) < 0.1f) { resizing = false; span = want; }
    if (resizing) { const float by = (want - span) * 0.12f; span += by; low -= by / 2; }
    const float way = (top + bottom - span) / 2 - low, edge = span * 0.22f;
    if (bottom < low + edge || top > low + span - edge) moving = true;
    if (std::abs(way) < 0.3f) moving = false;    // once it moves it goes all the way, so it doesn't creep along the edge
    if (moving) low += way * 0.12f;
}

void PitchGraph::paint(Canvas& c, bool) {
    constexpr int NAMES = 36;
    const uint32_t back = c.t.bevel ? 0x262626 : 0x12141a, dark = c.t.bevel ? 0x202020 : 0x171a22;
    const uint32_t line = c.t.bevel ? 0x323232 : 0x262a35, strong = c.t.bevel ? 0x4a4a4a : 0x3a4050, side = c.t.bevel ? 0x2e2e2e : 0x171a21;
    const Box in{box.x + NAMES, box.y, box.w - NAMES, box.h};
    const auto y_of = [&](float m) { return float(box.y) + float(box.h) * (1 - (m - low) / span); };
    c.clip(box);
    c.fill(box, back);
    c.fill({box.x, box.y, NAMES, box.h}, side);
    for (int n = int(std::floor(low)) - 1; n <= int(std::ceil(low + span)) + 1; ++n) {
        const int top = int(std::lround(y_of(float(n) + 0.5f))), bottom = int(std::lround(y_of(float(n) - 0.5f)));
        if (black_key(n)) c.fill({in.x, top, in.w, bottom - top}, dark);
        c.fill({in.x, bottom, in.w, 1}, n % 12 == 0 ? strong : line);
        const int name = (top + bottom) / 2 - 8;
        const bool room = float(box.h) / span >= 8, whole = name >= box.y && name + 16 <= box.y + box.h;
        if (whole && (n % 12 == 0 || n % 12 == 7 || (room && !black_key(n) && n % 12 != 4 && n % 12 != 11))) c.text({box.x, name, NAMES - 5, 16}, note_name(n), n % 12 == 0 ? c.t.text : c.t.dim, {8, n % 12 == 0}, Align::right);
    }
    c.clip(in);
    const float step = float(in.w - 6) / POINTS;
    const auto goes_on = [](const std::vector<float>& t, int i) { return i > 0 && t[size_t(i)] > 0 && t[size_t(i - 1)] > 0 && std::abs(t[size_t(i)] - t[size_t(i - 1)]) < 2.5f; };
    {                                            // after tuning: behind the coloured line, so it shows where the two differ
        const int n = int(tuned.size());
        std::vector<std::pair<float, float>> run;
        for (int i = std::max(0, n - POINTS); i <= n; ++i) {
            if (i == n || !goes_on(tuned, i)) { if (!run.empty()) c.curve(run, 2, c.t.text); run.clear(); }
            if (i < n && tuned[size_t(i)] > 0) run.push_back({float(in.x + in.w - 6) - float(n - 1 - i) * step, y_of(tuned[size_t(i)])});
        }
    }
    const int n = int(trail.size());
    std::vector<std::pair<float, float>> run;    // points in one colour
    uint32_t ink = 0;
    const auto draw = [&] { if (!run.empty()) c.curve(run, 3, ink); };
    for (int i = std::max(0, n - POINTS); i < n; ++i) {
        const float m = trail[size_t(i)];
        const std::pair<float, float> p{float(in.x + in.w - 6) - float(n - 1 - i) * step, y_of(m)};
        const bool joined = goes_on(trail, i) && !run.empty();
        const uint32_t now = close_colour(off_by(m));
        if (!joined || now != ink) {
            const auto last = run.empty() ? p : run.back();
            draw();
            run.clear();
            if (joined) run.push_back(last);
        }
        ink = now;
        if (m > 0) run.push_back(p);
    }
    draw();
    c.text({in.x + 6, in.y + 3, in.w - 12, 14}, "Colour: before   White: after", c.t.dim, {8}, Align::right);
    c.unclip();
    c.unclip();
}
