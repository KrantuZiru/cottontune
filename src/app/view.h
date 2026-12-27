// The main window's contents: layout, drawing and input. Knows nothing about the real window, so it can also
// be drawn straight to a picture.
#pragma once
#include <optional>
#include "app/effects.h"
#include "app/fit.h"
#include "app/model.h"
#include "app/pitch_view.h"
#include "app/ui_kit.h"

class View {
public:
    static constexpr int WIDTH = 660;        // the least
    explicit View(AppModel&);
    std::function<void(Drop&)> show_list;    // set by the window
    std::function<void()> show_help;
    std::function<void()> pick_voice;        // asks for a voice file
    std::function<void(const wchar_t*)> open_page;       // in the browser
    bool sync();                             // copies the model into the controls; true if anything visible changed
    int width() const { return width_; }
    int height() const { return height_; }
    void arrange(int width) { width_ = width; layout(); }        // units
    Needs needs() const { return {WIDTH, height_}; }             // the same height on every page, so the window stays put
    const std::vector<Box>& changed() const { return changed_; }         // the parts the last sync() changed
    void paint(HDC, float scale, std::optional<Box> only = {});
    const Theme& theme() const { return m_.settings().old_look ? OLD_LOOK : KRANTU; }

    void mouse_down(int x, int y);
    void mouse_move(int x, int y);
    void mouse_up(int x, int y);
    void mouse_leave();
    void mouse_cancel();                     // the press was taken away
    void double_click(int x, int y);
    bool key(int vk, bool shift);
    void type(wchar_t);
    Control* focused() const { return focus_; }
    const std::vector<std::unique_ptr<Control>>& controls() const { return all_; }

private:
    template <class T> T* add(T c = {}) {
        all_.push_back(std::make_unique<T>(std::move(c)));
        return static_cast<T*>(all_.back().get());
    }
    Label* label(const std::string&, Label::Tone = Label::normal);
    Tab* tab(const std::string& text, const std::string& hint, bool inner, std::function<void()> click);
    void layout();
    void put(Control*, Box);
    void line(int left, int right, int& y);
    void side_by_side(const std::vector<Control*>&, int left, int right, int y, int gap, int height);
    int lay_page(Panel, int y);              // where it ends
    void lay_sound_line(int y);
    void lay_guide();
    void open_panel(Panel);
    void show_group_of(const std::string& sound);
    bool mine_shown() const { return group_ + 1 == groups_.size(); }
    void more_tiles(size_t);
    void fill_tiles();
    int tile_rows() const;
    void name_sound(bool rename);
    void stop_naming();
    Control* at(int x, int y) const;
    static void fill_list(Drop*, const std::vector<Device>&, const std::string& id);

    AppModel& m_;
    std::vector<std::unique_ptr<Control>> all_;
    std::vector<Box> lines_;
    Control *focus_ = nullptr, *grabbed_ = nullptr, *hot_ = nullptr;
    bool keyboard_ = false;
    int width_ = WIDTH, height_ = 0;
    float late_ms_ = 0;                      // how late others hear you, as shown
    bool measuring_ = false;                 // laying out only to see how high it gets
    Box bar_;                                // behind the tabs
    std::vector<std::string> seen_;          // how each control looked; cleared to draw everything again
    std::vector<Box> changed_;

    TitleStrip* strip_;
    Label *mic_label_, *send_label_, *through_, *in_label_, *out_label_, *guide_in_label_, *delay_, *late_, *message_;
    Drop *mic_, *send_, *phones_;
    Button *on_, *bypass_, *mute_, *hear_;
    Slider* volume_;
    Check *low_, *old_, *segoe_, *above_, *shortcuts_, *autostart_;
    Meter *in_, *out_, *guide_in_;           // the first two always show, in the title strip

    Label *voice_label_, *speed_label_, *voice_text_;                    // changing the voice
    Drop *voice_, *speed_;
    Button *load_voice_, *remove_voice_, *parts_button_;
    Label* parts_text_;
    Check* voice_only_;
    Check* voice_smooth_;
    Slider* voice_pitch_;
    RangeSlider* voice_notes_;
    Drop* pitch_mode_;
    int really_voice_ = 0;                   // ticks left in which Remove removes

    std::vector<std::string> groups_;        // of presets, and Mine at the end
    size_t group_ = 0;                       // shown now
    std::vector<Tab*> tabs_;                 // of those groups
    std::vector<Button*> tiles_;
    std::vector<std::string> tile_sounds_;   // what the tiles choose
    std::vector<std::pair<Panel, Tab*>> pages_, inner_;            // the main tabs, and those inside one
    Label *about_, *key_label_;              // about the chosen sound
    Button* ask_key_;
    Drop *key_, *minor_;
    Button *song_, *use_key_;                // under Pitch and key

    ArtCard* art_;                           // under About
    Label *app_name_, *app_text_, *art_by_, *art_text_, *parts_;
    Button* page_;

    int step_ = 0;                           // of the guide
    Label *guide_count_, *guide_title_, *guide_text_;
    Button *show_guide_, *get_cable_, *skip_, *back_, *next_;

    NoteBox *sung_, *tuned_;
    PitchGraph* graph_;
    Label *from_label_, *song_text_;
    Drop* from_;
    Field* name_;
    Button *save_, *rename_, *delete_, *level_, *help_;
    Slider *polish_, *tune_, *space_;
    enum { not_naming, saving, renaming } naming_ = not_naming;
    int really_ = 0;                         // ticks left in which Delete deletes
    struct Row { Panel tab; const EffectRow* what; Check* on; Label* name; std::vector<Slider*> knobs; };
    std::vector<Row> rows_;
    Label* limiter_;
};
