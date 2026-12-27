#include "app/view.h"
#include "app/art.h"
#include "app/guide.h"
#include "app/sounds.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace {
constexpr int M = 16;          // margin
constexpr int ROW = 28;
constexpr int STRIP = 34, BAR = 42;                 // the title, and the tabs
constexpr int TILES_ACROSS = 4;
const char* const MINE = "Mine";
std::string ms(float v) { return std::to_string(int(std::lround(v))) + " ms"; }
}

View::View(AppModel& m) : m_(m) {
    strip_ = add<TitleStrip>();
    strip_->left = "Cottontune";

    const auto drop = [this](const char* empty, const char* hint, auto choose) {
        Drop* d = add<Drop>();
        d->empty = empty;
        d->hint = hint;
        d->choose = choose;
        d->open = [this](Drop& me) { if (show_list) show_list(me); };
        return d;
    };
    const auto button = [this](const char* hint, auto click) {
        Button* b = add<Button>();
        b->hint = hint;
        b->click = click;
        return b;
    };
    const auto check = [this](const char* text, const char* hint, auto change) {
        Check* c = add<Check>();
        c->text = text;
        c->hint = hint;
        c->change = change;
        return c;
    };

    on_ = button("Starts or stops using the microphone.", [this] { m_.set_on(!m_.settings().on); });
    mute_ = button("Sends silence.", [this] { m_.set_mute(!m_.muted()); });
    mute_->danger = true;
    bypass_ = button("Sends your plain voice, without any effects or new voice.", [this] { m_.set_bypass(!m_.settings().bypass); });
    bypass_->text = "MY REAL VOICE";
    hear_ = button("Plays what others hear into your headset.", [this] { m_.set_monitor(!m_.monitoring()); });
    hear_->text = "HEAR MYSELF";

    for (auto& b : built_in()) if (groups_.empty() || groups_.back() != b.group) groups_.push_back(b.group);
    groups_.push_back(MINE);
    for (size_t i = 0; i < groups_.size(); ++i) {
        tabs_.push_back(tab(groups_[i], i + 1 < groups_.size() ? "Shows these sounds." : "Shows the sounds you saved.", true, [this, i] { group_ = i; }));
    }
    show_group_of(m_.settings().sound);
    more_tiles(12);
    about_ = label("", Label::accent);
    about_->wrap = true;
    name_ = add<Field>();
    name_->hint = "Type a name, then press Enter.";
    save_ = button("Saves the sound as it is now, under a name you choose.", [this] { if (naming_) name_->done(); else name_sound(false); });
    rename_ = button("Gives this saved sound another name.", [this] { if (naming_) stop_naming(); else name_sound(true); });
    delete_ = button("Deletes this saved sound.", [this] {
        if (really_ > 0) { really_ = 0; m_.delete_sound(m_.settings().sound); }
        else really_ = 120;
    });
    name_->done = [this] {
        const std::string text = narrow(name_->text);
        if (!(naming_ == saving ? m_.save_sound(text) : m_.rename_sound(m_.settings().sound, text))) return;
        stop_naming();
        group_ = groups_.size() - 1;
    };
    name_->cancel = [this] { stop_naming(); };
    ask_key_ = button("Opens Pitch and key, where you can choose the song's key or let the app find it.", [this] { open_panel(Panel::pitch); });
    ask_key_->text = "Choose key";

    voice_label_ = label("Voice");
    voice_ = drop("My own voice", "Whose voice others hear.", [this](auto& path) { m_.choose_voice(path); });

    const std::tuple<Panel, const char*, const char*> pages[] = {
        {Panel::sounds, "Sounds", "100 ready-made sounds, and the ones you saved."},
        {Panel::adjust, "Adjust", "Changes the sound you picked, with three sliders or every effect on its own."},
        {Panel::voices, "Voices", "Changes your voice into another one."},
        {Panel::pitch, "Pitch and key", "Shows the note you're singing, and finds the key of a song."},
        {Panel::devices, "Settings", "Microphone, headset, shortcut keys and the set-up guide."},
        {Panel::about, "About", "Who made the app and its art."}};
    for (auto& [panel, text, hint] : pages) pages_.push_back({panel, tab(text, hint, false, [this, p = panel] { if (top_of(m_.settings().panel) != p) open_panel(p); })});
    const std::tuple<Panel, const char*, const char*> inner[] = {
        {Panel::adjust, "Sliders", "Three sliders that change everything at once."},
        {Panel::clean, "Clean-up", "Noise, loudness and tone."},
        {Panel::effects, "Effects", "Autotune, layers, echo and reverb."},
        {Panel::special, "Special", "Deeper or higher, robot, phone line and wobble."},
        {Panel::devices, "Devices", "Microphone, headset and levels. You rarely need these after setting up."},
        {Panel::options, "Options", "Starting with Windows, shortcut keys, how the app looks, and the set-up guide."}};
    for (auto& [panel, text, hint] : inner) inner_.push_back({panel, tab(text, hint, true, [this, p = panel] { open_panel(p); })});
    help_ = button("Setting up Discord, VRChat and Audacity, and what to do when something is wrong.", [this] { if (show_help) show_help(); });
    help_->text = "Help";
    message_ = label("", Label::dim);
    message_->wrap = true;

    mic_label_ = label("Mic");
    mic_ = drop("No microphone", "The microphone to use. The app remembers your favourites in order.", [this](auto& id) { m_.choose_mic(id); });
    send_label_ = label("Send to");
    send_ = drop("VB-CABLE not found", "Where your voice goes. Other programs then use CABLE Output as their microphone.", [this](auto& id) { m_.choose_cable(id); });
    through_ = label("Headset");
    phones_ = drop("Choose your headset", "Where Hear myself plays.", [this](auto& id) { m_.choose_monitor(id); });
    volume_ = add<Slider>();
    volume_->text = "Volume";
    volume_->hint = "How loud you hear yourself. It doesn't change what others hear.";
    volume_->min = info(P::monitor_gain_db).min; volume_->max = info(P::monitor_gain_db).max; volume_->home = info(P::monitor_gain_db).def;
    volume_->show = [](float v) { return std::to_string(int(std::lround(v))) + " dB"; };
    volume_->change = [this](float v) { m_.set_monitor_gain(v); };
    low_ = check("Low delay (no autotune)", "You hear yourself sooner, in your own voice, without autotune or layers. Others still get the full sound.",
                 [this](bool v) { m_.set_low_delay(v); });
    level_ = button("Listens for five seconds and sets this mic's level. Sing as loud as you usually do.", [this] { m_.begin_set_level(); });
    level_->text = "Set mic level";
    in_label_ = label("Mic", Label::title);
    in_ = add<Meter>();
    out_label_ = label("Out", Label::title);
    out_ = add<Meter>();
    for (Label* l : {in_label_, out_label_}) l->type = {10, true};
    guide_in_label_ = label("Mic");
    guide_in_ = add<Meter>();
    delay_ = label("", Label::dim);
    late_ = label("", Label::title);
    late_->type = {10, true};
    late_->align = Align::right;

    const auto main_slider = [this](const char* name, const char* hint, auto change) {
        Slider* x = add<Slider>();
        x->text = name;
        x->hint = hint;
        x->label_width = 50;
        x->value_width = 30;
        x->change = [change](float v) { change(int(std::lround(v))); };
        return x;
    };
    polish_ = main_slider("Polish", "Evens out loud and quiet notes, clears up muddiness and softens sharp \"s\" sounds.", [this](int v) { m_.set_polish(v); });
    tune_ = main_slider("Tune", "How firmly your voice is moved to the right notes: off, gentle, or robotic.", [this](int v) { m_.set_tune(v); });
    space_ = main_slider("Space", "How much reverb and echo.", [this](int v) { m_.set_space(v); });

    key_label_ = label("Key");
    key_ = drop("", "The key of the song. Autotune then only aims for notes that belong to it.",
                [this](auto& id) { m_.set_key(std::stoi(id), m_.settings().key_minor); });
    key_->items = {{"-1", "Don't know"}};
    const char* keys[] = {"C", "C# / Db", "D", "D# / Eb", "E", "F", "F# / Gb", "G", "G# / Ab", "A", "A# / Bb", "B"};
    for (int i = 0; i < 12; ++i) key_->items.push_back({std::to_string(i), keys[i]});
    minor_ = drop("", "Major keys often sound bright, minor keys sad or dark.", [this](auto& id) { m_.set_key(m_.settings().key_root, id == "1"); });
    minor_->items = {{"0", "Major"}, {"1", "Minor"}};
    sung_ = add<NoteBox>();
    sung_->title = "Before tuning";
    tuned_ = add<NoteBox>();
    graph_ = add<PitchGraph>();
    song_ = button("Listens to a song playing on this PC until it knows the key. Nothing is recorded.", [this] { m_.listen_to_song(); });
    from_label_ = label("from");
    from_ = drop("Choose a program", "The program the song is playing in. Listening to only that one keeps voices and games out.", [this](auto& id) { m_.choose_program(id); });
    from_->open = [this](Drop& me) {
        m_.look_for_programs();
        sync();
        if (show_list) show_list(me);
    };
    use_key_ = button("Sets Key, so autotune only aims for notes that fit the song.", [this] { m_.use_song_key(); });
    use_key_->text = "Use this key";
    song_text_ = label("", Label::accent);
    if (m_.settings().panel == Panel::pitch) m_.look_for_programs();

    load_voice_ = button("Adds an RVC or HSVC voice file (.pth) to the list and starts using it. The file stays where it is.", [this] { if (pick_voice) pick_voice(); });
    load_voice_->text = "Load voice...";
    remove_voice_ = button("Takes this voice off the list and goes back to your own. The file is kept.", [this] {
        if (really_voice_ > 0) { really_voice_ = 0; m_.remove_voice(m_.settings().voice); }
        else really_voice_ = 120;
    });
    voice_pitch_ = add<Slider>();
    voice_pitch_->text = "Pitch";
    voice_pitch_->hint = "Moves the new voice higher or lower, in piano keys. Try +12 from a low voice to a high one, or -12 the other way.";
    voice_pitch_->min = info(P::voice_pitch).min; voice_pitch_->max = info(P::voice_pitch).max;
    voice_pitch_->show = [](float v) { const int n = int(std::lround(v)); return (n > 0 ? "+" : "") + std::to_string(n); };
    voice_pitch_->change = [this](float v) { m_.set_voice_pitch(int(std::lround(v))); };
    voice_notes_ = add<RangeSlider>();
    voice_notes_->text = "Pitch";
    voice_notes_->hint = "The lowest and highest notes for the new voice. It follows your ups and downs, and moves with you if you talk higher or lower.";
    voice_notes_->min = info(P::voice_low).min; voice_notes_->max = info(P::voice_high).max;
    voice_notes_->home_low = info(P::voice_low).def; voice_notes_->home_high = info(P::voice_high).def;
    voice_notes_->show = [](float v) { return note_name(int(std::lround(v))); };
    voice_notes_->change = [this](float low, float high) { m_.set_voice_notes(int(std::lround(low)), int(std::lround(high))); };
    pitch_mode_ = drop("", "Range keeps the new voice between two notes and adapts to yours: best for talking. Fixed stays the same distance from yours: best for songs.",
                       [this](auto& id) { m_.set_voice_range(id == "1"); });
    pitch_mode_->items = {{"0", "Fixed"}, {"1", "Range"}};
    speed_label_ = label("Speed");
    speed_ = drop("", "Quick has the shortest delay. Balanced and Steady add more, but leave fewer gaps when a game keeps the graphics card busy.",
                  [this](auto& id) { m_.set_voice_speed(std::stoi(id)); });
    speed_->items = {{"0", "Quick"}, {"1", "Balanced"}, {"2", "Steady"}};
    voice_only_ = check("Ignore noises", "Keeps key presses, clicks and desk bumps from turning into the new voice. Untick it if you want to whisper.",
                        [this](bool v) { m_.set_voice_only(v); });
    voice_smooth_ = check("Smoother words", "The new voice hears a little further ahead, so words start and end better. Adds about 60 ms of delay, except on Steady.",
                          [this](bool v) { m_.set_voice_smooth(v); });
    voice_text_ = label("", Label::accent);
    voice_text_->wrap = true;
    parts_button_ = button("Downloads two files from huggingface.co and puts them together, while the app keeps working. If you stop, it carries on from there next time.",
                           [this] { if (m_.adding_parts()) m_.stop_adding_parts(); else m_.add_hsvc_parts(); });
    parts_text_ = label("", Label::dim);
    parts_text_->wrap = true;

    for (auto& g : effect_groups()) for (auto& row : g.rows) {
        Row x{g.tab, &row, nullptr, nullptr, {}};
        if (row.on) x.on = check(row.name, row.hint, [this, p = *row.on](bool v) { m_.edit(p, v); });
        else x.name = label(row.name);
        for (auto& k : row.knobs) {
            Slider* s = add<Slider>();
            s->text = k.name;
            s->hint = row.hint;
            s->min = info(k.p).min; s->max = info(k.p).max; s->step = k.step;
            s->show = k.show;
            s->change = [this, p = k.p](float v) { m_.edit(p, v); };
            x.knobs.push_back(s);
        }
        rows_.push_back(x);
    }
    limiter_ = label("Always on. It stops the sound from getting too loud and distorting.", Label::dim);

    old_ = check("Dark blue colours", "Dark blue instead of the usual grey and orange.", [this](bool v) { m_.set_look(v, m_.settings().segoe); });
    segoe_ = check("Newer font", "A more modern font, Segoe UI.", [this](bool v) { m_.set_look(m_.settings().old_look, v); });
    autostart_ = check("Start with Windows", "Opens the app, minimised, when you sign in. It carries on as you left it: if it was on, your mic is on.",
                       [this](bool v) { m_.set_autostart(v); });
    above_ = check("Always on top", "Keeps this window above other windows.", [this](bool v) { m_.set_on_top(v); });
    shortcuts_ = check("Shortcut keys", "Ctrl+Alt+M mutes and Ctrl+Alt+B is My real voice, also while you're in a game. A short sound tells you it worked.",
                       [this](bool v) { m_.set_shortcuts(v); });
    show_guide_ = button("Goes through setting up again, step by step.", [this] { step_ = 0; m_.set_guide(true); });
    show_guide_->text = "Set-up guide";

    all_.push_back(std::make_unique<ArtCard>(ART_KANATA10));
    art_ = static_cast<ArtCard*>(all_.back().get());
    app_name_ = label("Cottontune");
    app_name_->type = {15, true};
    app_text_ = label("Live singing effects and voice changing.\nMade by Krantu.");
    app_text_->wrap = true;
    art_by_ = label("Art by Kanata10", Label::accent);
    art_by_->type = {13, true};
    art_text_ = label("Thank you for the drawing! It belongs to the artist, so please ask Kanata10 before you use it anywhere else.");
    art_text_->wrap = true;
    parts_ = label("Built on ONNX Runtime, DirectML, RVC and HSVC. Their licences are on the GitHub page.", Label::dim);
    parts_->wrap = true;
    page_ = button("Opens github.com in your browser.", [this] { if (open_page) open_page(HOME_PAGE); });
    page_->text = "Open the GitHub page";

    guide_count_ = label("", Label::dim);
    guide_title_ = label("");
    guide_title_->type = {15, true};
    guide_text_ = label("");
    guide_text_->type = {11, false};
    guide_text_->wrap = true;
    get_cable_ = button("Opens vb-audio.com in your browser.", [this] { if (open_page) open_page(CABLE_PAGE); });
    get_cable_->text = "Open the VB-CABLE page";
    skip_ = button("Closes the guide. You can open it again under Settings, Options.", [this] { m_.set_guide(false); });
    skip_->text = "Skip";
    back_ = button("", [this] { step_ = std::max(0, step_ - 1); });
    back_->text = "Back";
    next_ = button("", [this] {
        if (step_ + 1 < GUIDE_STEPS) { ++step_; return; }
        step_ = 0;
        m_.set_guide(false);
        m_.set_panel(Panel::sounds);                         // "pick a sound and sing"
    });
    sync();
}

void View::open_panel(Panel p) {
    m_.set_panel(p);
    if (p == Panel::pitch) m_.look_for_programs();
}
void View::show_group_of(const std::string& sound) {
    group_ = groups_.size() - 1;
    if (const Preset* p = built_in(sound)) group_ = size_t(std::find(groups_.begin(), groups_.end(), p->group) - groups_.begin());
}
void View::more_tiles(size_t n) {
    while (tiles_.size() < n) {
        Button* b = add<Button>();
        b->click = [this, i = tiles_.size()] {
            const std::string name = tile_sounds_[i];
            if (name.empty()) { name_sound(false); return; }
            if (naming_) stop_naming();
            m_.choose_sound(name);
        };
        tiles_.push_back(b);
    }
}
// Which sounds the tiles stand for. An empty name is "Save current".
void View::fill_tiles() {
    tile_sounds_.clear();
    const Settings& s = m_.settings();
    if (mine_shown()) {
        for (auto& [name, _] : s.mine) tile_sounds_.push_back(name);
        tile_sounds_.push_back("");
    }
    else for (auto& b : built_in()) if (b.group == groups_[group_]) tile_sounds_.push_back(b.name);
    more_tiles(tile_sounds_.size());
    for (size_t i = 0; i < tile_sounds_.size(); ++i) {
        const std::string& name = tile_sounds_[i];
        const Preset* p = built_in(name);
        tiles_[i]->text = name.empty() ? "+ Save current" : name;
        tiles_[i]->detail = p ? p->about : "";
        tiles_[i]->hint = p ? "" : name.empty() ? "Saves the sound as it is now, under a name you choose." : "A sound you saved.";
        tiles_[i]->on = !name.empty() && name == s.sound;
    }
}
int View::tile_rows() const { return std::max(3, int(tile_sounds_.size() + TILES_ACROSS - 1) / TILES_ACROSS); }

Tab* View::tab(const std::string& text, const std::string& hint, bool inner, std::function<void()> click) {
    Tab* t = add<Tab>();
    t->text = text;
    t->hint = hint;
    t->inner = inner;
    t->click = std::move(click);
    return t;
}
Label* View::label(const std::string& text, Label::Tone tone) {
    Label* l = add<Label>();
    l->text = text;
    l->tone = tone;
    return l;
}

void View::put(Control* c, Box b) {
    if (measuring_) return;
    c->box = b;
    c->visible = true;
}
void View::line(int left, int right, int& y) {
    if (!measuring_) lines_.push_back({left, y, right - left, 2});
    y += 12;
}
void View::side_by_side(const std::vector<Control*>& all, int left, int right, int y, int gap, int height) {        // all as wide
    const int n = int(all.size()), room = right - left + gap;
    for (int i = 0; i < n; ++i) { const int x = left + room * i / n; put(all[size_t(i)], {x, y, left + room * (i + 1) / n - gap - x, height}); }
}

// From top to bottom: the title with the levels, the four big buttons, the tabs, one page, and what is going on.
void View::layout() {
    for (auto& c : all_) c->visible = false;
    lines_.clear();
    const int left = M, right = width_ - M;
    put(strip_, {0, 0, width_, STRIP});
    const int late = 58, meter = std::clamp((width_ - 284) / 2, 120, 260), out = width_ - 12 - late - 6 - meter, in = out - 44 - meter;
    put(late_, {width_ - 12 - late, 8, late, 18});
    put(in_label_, {in - 36, 8, 34, 18});
    put(in_, {in, 8, meter, 18});
    put(out_label_, {out - 34, 8, 32, 18});
    put(out_, {out, 8, meter, 18});

    int y = STRIP + 12;
    const int buttons = y, bar = y + 42 + 12, page = bar + BAR + 12;
    int end = page;                                          // every page gets the room of the highest
    measuring_ = true;
    for (int p = 0; p <= int(Panel::special); ++p) end = std::max(end, lay_page(Panel(p), page));
    measuring_ = false;
    end += 8;
    height_ = end + 12 + 36 + 8;

    bar_ = {};
    if (m_.guide()) { lay_guide(); return; }
    side_by_side({on_, mute_, bypass_, hear_}, left, right, buttons, 8, 42);
    bar_ = {0, bar, width_, BAR};
    const int help = 64, room = right - left - help - 16;
    constexpr int PARTS[] = {5, 5, 5, 7, 5, 5};                  // of the width: one name is longer
    for (int i = 0, from = 0; i < int(pages_.size()); from += PARTS[i++]) put(pages_[size_t(i)].second, {left + room * from / 32, bar + 5, room * PARTS[i] / 32 - 3, BAR - 5});
    put(help_, {right - help, bar + 6, help, BAR - 14});
    lay_page(m_.settings().panel, page);
    line(left, right, end);
    put(message_, {left, end, right - left, 36});
}

// Which sound this is about, and what can be done with it.
void View::lay_sound_line(int y) {
    int end = width_ - M;
    const Settings& s = m_.settings();
    const auto from_right = [&](Control* c, int w) { put(c, {end - w, y + 4, w, ROW}); end -= w + 6; };
    if (naming_) {
        from_right(rename_, 76);
        from_right(save_, 76);
        put(name_, {M, y + 4, end - M, ROW});
        return;
    }
    if (s.panel == Panel::sounds && mine_shown() && s.mine.contains(s.sound)) { from_right(delete_, 72); from_right(rename_, 76); }
    if (m_.edited()) from_right(save_, 84);
    if (!m_.note().empty()) from_right(ask_key_, 92);
    put(about_, {M, y, end - M - 4, 36});
}

int View::lay_page(Panel page, int y) {
    const Settings& s = m_.settings();
    const int left = M, right = width_ - M;
    std::vector<Control*> inside;
    if (page == Panel::sounds) inside.assign(tabs_.begin(), tabs_.end());
    else for (auto& [panel, b] : inner_) if (top_of(panel) == top_of(page)) inside.push_back(b);
    if (!inside.empty()) {
        const size_t across = page == Panel::sounds ? 6 : inside.size();
        for (size_t i = 0; i < inside.size(); i += across) {
            const size_t end = std::min(inside.size(), i + across);
            side_by_side({inside.begin() + long(i), inside.begin() + long(end)}, left, std::min(right, left + (right - left + 4) / 6 * int(across)), y - 4, 4, 30);
            y += 30;
        }
        y -= 4;
        line(left, right, y);
    }
    switch (page) {
        case Panel::sounds: {
            const int across = right - left + 8, high = mine_shown() ? 42 : 80;
            for (size_t i = 0; i < tile_sounds_.size(); ++i) {
                const int c = int(i) % TILES_ACROSS, x = left + across * c / TILES_ACROSS;
                put(tiles_[i], {x, y + int(i) / TILES_ACROSS * (high + 8), left + across * (c + 1) / TILES_ACROSS - 8 - x, high});
            }
            y += tile_rows() * (high + 8);
            lay_sound_line(y);
            y += 36;
            break;
        }
        case Panel::adjust:
            y += 6;
            for (Slider* x : {polish_, tune_, space_}) { put(x, {left, y, right - left, ROW}); y += ROW + 12; }
            lay_sound_line(y);
            y += 36;
            break;
        case Panel::clean: case Panel::effects: case Panel::special:
            for (auto& row : rows_) {
                if (row.tab != page) continue;
                put(row.on ? static_cast<Control*>(row.on) : row.name, {left, y, 124, 24});
                if (row.name) put(limiter_, {left + 134, y, right - (left + 134), 24});
                const int half_knob = (right - (left + 134) - 16) / 2;
                for (size_t k = 0; k < row.knobs.size(); ++k) {
                    row.knobs[k]->label_width = 98;
                    put(row.knobs[k], {left + 134 + int(k % 2) * (half_knob + 16), y + int(k / 2) * 26, half_knob, 24});
                }
                y += 26 * std::max(1, int(row.knobs.size() + 1) / 2) + 2;
            }
            y += 4;
            lay_sound_line(y);
            y += 36;
            break;
        case Panel::voices: {
            put(voice_label_, {left, y, 54, ROW});
            put(voice_, {left + 54, y, right - left - 54, ROW});
            y += ROW + 12;
            put(load_voice_, {left, y, 110, ROW});
            put(remove_voice_, {left + 118, y, 76, ROW});
            put(speed_, {right - 120, y, 120, ROW});
            put(speed_label_, {right - 120 - 48, y, 46, ROW});
            y += ROW + 12;
            voice_pitch_->label_width = 46;
            voice_pitch_->value_width = 34;
            const Voice* v = nullptr;
            for (auto& x : s.voices) if (x.path == s.voice) v = &x;
            put(pitch_mode_, {right - 100, y, 100, ROW});
            put(v && v->range ? static_cast<Control*>(voice_notes_) : voice_pitch_, {left, y, right - 100 - 10 - left, ROW});
            y += ROW + 12;
            put(voice_only_, {left, y, 130, 22});
            put(voice_smooth_, {left + 150, y, 140, 22});
            y += 22 + 12;
            put(voice_text_, {left, y, right - left, 52});
            y += 52 + 8;
            if (!m_.can_change_voice()) put(page_, {left, y, 180, 34});
            else if (m_.hsvc() == HsvcParts::missing) {
                put(parts_button_, {left, y + 2, 130, ROW});
                put(parts_text_, {left + 142, y - 2, right - left - 142, 40});
            }
            y += 38;
            break;
        }
        case Panel::pitch: {
            put(key_label_, {left, y, 40, ROW});
            put(key_, {left + 40, y, 130, ROW});
            put(minor_, {left + 178, y, 94, ROW});
            if (m_.song_key_known()) put(use_key_, {right - 116, y, 116, ROW});
            y += ROW + 10;
            const int box = std::clamp((right - left) / 4, 156, 220), high = 240;
            put(sung_, {left, y, box, high});
            put(tuned_, {left + box + 8, y, box, high});
            put(graph_, {left + 2 * (box + 8), y, right - (left + 2 * (box + 8)), high});
            y += high + 10;
            put(song_, {left, y, 124, ROW});
            put(from_label_, {left + 132, y, 34, ROW});
            put(from_, {left + 168, y, right - left - 168, ROW});
            y += ROW + 6;
            put(song_text_, {left, y, right - left, 20});
            y += 20;
            break;
        }
        case Panel::devices: {
            const auto named = [&](Label* l, Control* c) { put(l, {left, y, 70, ROW}); put(c, {left + 70, y, right - left - 70, ROW}); y += ROW + 12; };
            named(mic_label_, mic_);
            named(send_label_, send_);
            named(through_, phones_);
            const int half = (right - left - 16) / 2;
            volume_->label_width = 64;
            put(volume_, {left, y, half, ROW});
            put(low_, {left + half + 16, y, half, ROW});
            y += ROW + 12;
            put(level_, {left, y, 116, ROW});
            put(delay_, {left + half + 16, y, half, ROW});
            y += ROW;
            break;
        }
        case Panel::options: {
            const int half = (right - left) / 2;
            Control* boxes[] = {autostart_, shortcuts_, above_, old_, segoe_};
            for (int i = 0; i < 5; ++i) put(boxes[i], {left + i % 2 * half, y + i / 2 * 32, 180, 22});
            y += 3 * 32 + 8;
            put(show_guide_, {left, y, 130, 32});
            y += 32;
            break;
        }
        case Panel::about: {
            const int tall = 320, wide = 268, x = left + wide + 20;
            put(art_, {left, y, wide, tall});
            put(app_name_, {x, y, right - x, 30});
            put(app_text_, {x, y + 34, right - x, 40});
            put(art_by_, {x, y + 94, right - x, 26});
            put(art_text_, {x, y + 124, right - x, 72});
            put(parts_, {x, y + 210, right - x, 56});
            put(page_, {x, y + tall - 34, 180, 34});
            y += tall;
            break;
        }
    }
    return y;
}

void View::lay_guide() {
    const int left = M + 14, right = width_ - M - 14;
    int y = STRIP + 26;
    put(guide_count_, {left, y, right - left, 20});
    y += 24;
    put(guide_title_, {left, y, right - left, 32});
    y += 32 + 10;
    const bool programs = step_ == guide_programs;
    put(guide_text_, {left, y, right - left, programs ? 150 : 84});
    y += programs ? 162 : 96;
    const auto meter = [&] { put(guide_in_label_, {left, y, 34, 22}); put(guide_in_, {left + 38, y, right - left - 38, 22}); };
    if (step_ == guide_mic) {
        put(mic_, {left, y, right - left - 138, 32});
        put(on_, {right - 130, y, 130, 32});
        y += 44;
        meter();
    } else if (step_ == guide_level) {
        put(level_, {left, y, 150, 32});
        y += 44;
        meter();
    } else if (step_ == guide_listen) {
        put(phones_, {left, y, right - left - 158, 32});
        put(hear_, {right - 150, y, 150, 32});
    } else if (!m_.has_cable()) put(get_cable_, {left, y, 210, 32});
    y = height_ - 14 - 34;                                   // at the bottom, whichever step it is
    put(skip_, {left, y, 90, 34});
    put(next_, {right - 120, y, 120, 34});
    if (step_ > 0) put(back_, {right - 120 - 98, y, 90, 34});
    y -= 14;
    lines_.push_back({left, y, right - left, 2});
    put(message_, {left, y - 46, right - left, 36});
}

void View::fill_list(Drop* d, const std::vector<Device>& list, const std::string& id) {
    d->items.clear();
    for (auto& x : list) d->items.push_back({x.id, x.name});
    d->id = id;
}

bool View::sync() {
    const Settings& s = m_.settings();
    const Status st = m_.status();
    const int up = int(std::lround(st.voice_shift));
    voice_notes_->now = !s.on || s.voice.empty() ? "" : std::string("now ") + (up > 0 ? "+" : "") + std::to_string(up);
    fill_list(mic_, m_.mics(), m_.mic_id());
    fill_list(send_, m_.cables(), m_.cable_id());
    fill_list(phones_, m_.monitors(), m_.monitor_id());
    on_->on = s.on;
    on_->text = s.on ? "ON" : "TURN ON";
    bypass_->on = s.bypass;
    mute_->on = m_.muted();
    mute_->text = mute_->on ? "MUTED" : "MUTE";
    hear_->on = m_.monitoring();
    const auto show_value = [this](Slider* x, float v) { if (grabbed_ != x) x->value = v; };
    show_value(volume_, s.monitor_gain_db);

    if (really_ > 0) --really_;
    const Sound now_on = chosen(s);
    const Preset* preset = built_in(s.sound);
    for (size_t i = 0; i < tabs_.size(); ++i) tabs_[i]->on = i == group_;
    fill_tiles();
    save_->text = naming_ ? "Save" : "Save as...";
    rename_->text = naming_ ? "Cancel" : "Rename";
    delete_->text = really_ > 0 ? "Really?" : "Delete";
    const bool here = s.panel == Panel::sounds && preset && preset->group == groups_[group_];      // its tile is lit, and says it all
    about_->text = (m_.edited() || !here ? "Now: " + s.sound : "") + (m_.edited() ? " (edited)" : "");
    if (!m_.note().empty()) about_->text += (about_->text.empty() ? "" : ". ") + m_.note();
    show_value(polish_, float(now_on.polish));
    show_value(tune_, float(now_on.tune));
    show_value(space_, float(now_on.space));
    const Sound saved = saved_as(s);
    polish_->home = float(saved.polish);
    tune_->home = float(saved.tune);
    space_->home = float(saved.space);
    key_->id = std::to_string(s.key_root);
    minor_->id = std::to_string(s.key_minor);
    minor_->enabled = s.key_root >= 0;
    for (auto& [panel, b] : pages_) b->on = panel == top_of(s.panel);
    for (auto& [panel, b] : inner_) b->on = panel == s.panel;
    song_->text = m_.hearing_song() ? "Stop listening" : "Listen to song";
    song_->on = m_.hearing_song();
    from_->items.clear();
    for (auto& p : m_.programs()) from_->items.push_back({p.id, p.name});
    from_->id = m_.program_id();
    song_text_->text = !m_.song_text().empty() ? m_.song_text() : "Play the song, then press Listen to song to find its key.";
    if (s.panel == Panel::pitch) {
        sung_->note = m_.sung();
        sung_->idle = s.on ? "Sing a note" : "Turn the app on, then sing a note";
        const auto& t = m_.trail();
        graph_->trail.assign(t.end() - long(std::min<size_t>(t.size(), PitchGraph::POINTS)), t.end());
        graph_->follow();
        tuned_->note = m_.tuned();
        tuned_->idle = sung_->idle;
        tuned_->title = s.bypass ? "After (real voice)" : !s.voice.empty() ? "After (new voice)"
                        : m_.values().at(P::robot_on) + m_.values().at(P::shift_on) > 0 ? "After effects"
                        : m_.values().at(P::tune_on) == 0 ? "After (autotune off)" : "After tuning";
        const auto& a = m_.tuned_trail();
        graph_->tuned.assign(a.end() - long(std::min<size_t>(a.size(), PitchGraph::POINTS)), a.end());
    }
    const Values as_saved = resolve(saved, {}, s.key_root, s.key_minor).values;
    for (auto& row : rows_) {
        if (row.on) row.on->on = m_.values().at(*row.what->on) != 0;
        for (size_t i = 0; i < row.knobs.size(); ++i) {
            const P p = row.what->knobs[i].p;
            show_value(row.knobs[i], m_.values().at(p));
            row.knobs[i]->home = as_saved.at(p);
            row.knobs[i]->enabled = s.key_root >= 0 || (p != P::harm_up && p != P::harm_down);
        }
    }
    if (really_voice_ > 0) --really_voice_;
    voice_->items = {{"", "My own voice"}};
    Voice voice;
    for (auto& v : s.voices) {
        voice_->items.push_back({v.path, v.name});
        if (v.path == s.voice) voice = v;
    }
    const bool changing = !s.voice.empty();
    voice_->id = s.voice;
    voice_->enabled = m_.can_change_voice() || changing;
    load_voice_->enabled = speed_->enabled = m_.can_change_voice();
    remove_voice_->text = really_voice_ > 0 ? "Really?" : "Remove";
    remove_voice_->enabled = voice_pitch_->enabled = voice_notes_->enabled = pitch_mode_->enabled = changing;
    show_value(voice_pitch_, float(voice.pitch));
    if (grabbed_ != voice_notes_) { voice_notes_->low = float(voice.low); voice_notes_->high = float(voice.high); }
    pitch_mode_->id = voice.range ? "1" : "0";
    speed_->id = std::to_string(s.voice_speed);
    voice_only_->on = s.voice_only;
    voice_only_->enabled = changing;
    voice_smooth_->on = s.voice_smooth;
    voice_smooth_->enabled = changing;
    voice_text_->text = m_.voice_text();
    parts_button_->text = m_.adding_parts() ? "Stop" : "Add HSVC parts";
    parts_text_->text = m_.parts_text();
    low_->on = s.low_delay;
    old_->on = s.old_look;
    segoe_->on = s.segoe;
    above_->on = s.on_top;
    autostart_->on = m_.autostarts();
    autostart_->enabled = m_.can_autostart();
    shortcuts_->on = s.shortcuts;
    message_->tone = m_.urgent() || !m_.warning().empty() ? Label::accent : Label::dim;
    in_->db = std::floor(m_.in_level() * 2) / 2;                   // half dB steps, so it is only drawn when it shows
    guide_in_->db = in_->db;
    out_->db = std::floor(m_.out_level() * 2) / 2;
    delay_->text = s.on && m_.monitoring() && st.monitor_delay_ms > 0 ? "You hear yourself " + ms(st.monitor_delay_ms) + " late" : "";
    if (!s.on || st.delay_ms <= 0) late_ms_ = 0;
    else if (std::abs(st.delay_ms - late_ms_) > 2) late_ms_ = st.delay_ms;          // it always moves a little, which is no news
    late_->text = late_ms_ > 0 ? ms(late_ms_) : "-- ms";
    message_->text = m_.urgent() ? m_.message()
                     : hot_ && !hot_->hint.empty() ? hot_->hint
                     : !m_.message().empty() ? m_.message()
                     : !s.on ? (m_.monitoring() ? "Turn the app on to hear yourself." : "Off. Press TURN ON to start.")
                     : st.state == Status::recovering ? "Opening your devices..."
                     : m_.muted() ? "Muted. Others hear silence."
                     : s.bypass && !changing ? "Others hear your plain voice, without effects."
                     : changing && s.bypass ? "Others hear your real voice, not the new one."
                     : changing && m_.voice_state() == VoiceStage::failed ? "Others hear silence. Choose the voice again to retry, or My own voice."
                     : changing && m_.voice_state() == VoiceStage::loading ? "Others hear silence until the voice is ready."
                     : "Running. In Discord, VRChat or Audacity, choose CABLE Output as the microphone.";
    if (m_.guide()) {
        const GuidePage page = guide_page(step_, s.on, m_.has_cable());
        guide_count_->text = "Step " + std::to_string(step_ + 1) + " of " + std::to_string(GUIDE_STEPS);
        guide_title_->text = page.title;
        guide_text_->text = page.text;
        next_->text = step_ + 1 < GUIDE_STEPS ? "Next" : "Done";
        next_->on = true;
        if (!s.on && !m_.urgent() && m_.message().empty() && !(hot_ && !hot_->hint.empty())) message_->text = "";
    }
    layout();

    // One line about each control, so only those that look different are drawn again.
    std::vector<std::string> looks{std::to_string(height_) + "x" + std::to_string(width_) + (s.old_look ? "o" : "k") + (s.segoe ? "s" : "m") + std::to_string(int(s.panel)) + "p" + std::to_string(group_) +
                                   (m_.guide() ? "g" + std::to_string(step_) : "") + (naming_ ? "n" : "-")};
    for (auto& c : all_) {
        std::string now{c->visible ? (c->enabled ? '1' : '2') : '0'};
        if (!c->visible) {}
        else if (auto* l = dynamic_cast<Label*>(c.get())) now += l->text;
        else if (auto* b = dynamic_cast<Button*>(c.get())) now += b->text + (b->hot ? "h" : "") + (b->on ? "+" : "-") + (b->down ? "d" : "u");
        else if (auto* k = dynamic_cast<Check*>(c.get())) now += k->on ? "+" : "-";
        else if (auto* v = dynamic_cast<Slider*>(c.get())) now += std::to_string(v->value);
        else if (auto* p = dynamic_cast<RangeSlider*>(c.get())) now += std::to_string(p->low) + " " + std::to_string(p->high) + p->now;
        else if (auto* d = dynamic_cast<Drop*>(c.get())) { now += d->id; for (auto& i : d->items) now += i.text; }
        else if (auto* f = dynamic_cast<Field*>(c.get())) now += narrow(f->text);
        else if (auto* e = dynamic_cast<Meter*>(c.get())) now += std::to_string(e->db);
        else if (auto* n = dynamic_cast<NoteBox*>(c.get())) now += n->title + n->idle + std::to_string(n->note.midi) + (n->note.singing ? "+" : "-") + std::to_string(n->note.kind) + std::to_string(n->note.held);
        else if (auto* g = dynamic_cast<PitchGraph*>(c.get())) now += !g->empty() ? std::to_string(m_.sung_count()) : "";
        looks.push_back(std::move(now));
    }
    changed_.clear();
    if (seen_.size() != looks.size() || seen_[0] != looks[0]) changed_.push_back({0, 0, width_ + 2, height_ + 4});
    else for (size_t i = 0; i < all_.size(); ++i)
        if (seen_[i + 1] != looks[i + 1]) changed_.push_back(all_[i]->box.inset(-4));          // the keyboard's outline sticks out a little
    seen_ = std::move(looks);
    return !changed_.empty();
}

void View::name_sound(bool rename) {
    naming_ = rename ? renaming : saving;
    name_->text = m_.settings().mine.contains(m_.settings().sound) ? widen(m_.settings().sound) : L"";
    focus_ = name_;
}
void View::stop_naming() {
    naming_ = not_naming;
    focus_ = save_;
}
void View::type(wchar_t c) {
    if (focus_ && focus_->visible && focus_->type(c)) seen_.clear();
}

void View::paint(HDC dc, float scale, std::optional<Box> only) {
    const Box part = only.value_or(Box{0, 0, width_ + 2, height_ + 4});
    const auto touches = [&](Box b) {
        b = b.inset(-4);
        return b.x < part.x + part.w && part.x < b.x + b.w && b.y < part.y + part.h && part.y < b.y + b.h;
    };
    Canvas c(dc, scale, theme(), m_.settings().segoe);
    c.clip(part);
    c.fill(part, c.t.window);
    if (bar_.h > 0 && touches(bar_)) {
        c.fill(bar_, c.t.panel);
        c.fill({bar_.x, bar_.y + bar_.h - 2, bar_.w, 2}, c.t.light);
    }
    for (auto& l : lines_) if (touches(l)) { c.fill({l.x, l.y, l.w, 1}, c.t.shadow); c.fill({l.x, l.y + 1, l.w, 1}, c.t.light); }
    for (auto& x : all_) if (x->visible && touches(x->box)) x->paint(c, keyboard_ && x.get() == focus_);
    c.unclip();
}

Control* View::at(int x, int y) const {
    for (auto it = all_.rbegin(); it != all_.rend(); ++it)
        if ((*it)->visible && (*it)->enabled && (*it)->takes_focus() && (*it)->box.has(x, y)) return it->get();
    return nullptr;
}
void View::mouse_down(int x, int y) {
    keyboard_ = false;
    Control* c = at(x, y);
    if (!c) return;
    focus_ = c;
    grabbed_ = c;
    if (c != delete_) really_ = 0;
    if (c != remove_voice_) really_voice_ = 0;
    c->press(x, y);
}
void View::mouse_move(int x, int y) {
    if (grabbed_) { grabbed_->drag(x, y); return; }
    Control* c = at(x, y);
    if (c == hot_) return;
    if (hot_) hot_->hot = false;
    hot_ = c;
    if (hot_) hot_->hot = true;
    seen_.clear();
}
void View::mouse_up(int x, int y) {
    if (Control* c = std::exchange(grabbed_, nullptr)) c->release(x, y);
    seen_.clear();
}
void View::mouse_cancel() {
    if (Control* c = std::exchange(grabbed_, nullptr)) { c->cancel(); seen_.clear(); }
}
void View::mouse_leave() {
    if (hot_) hot_->hot = false;
    hot_ = nullptr;
    seen_.clear();
}
void View::double_click(int x, int y) {
    if (auto* s = dynamic_cast<Slider*>(at(x, y))) s->set(s->home);
    else if (auto* r = dynamic_cast<RangeSlider*>(at(x, y))) r->set(r->home_low, r->home_high);
    else mouse_down(x, y);
}
bool View::key(int vk, bool shift) {
    keyboard_ = true;
    seen_.clear();
    if (vk == VK_TAB) {
        const int n = int(all_.size());
        int i = -1;
        for (int k = 0; k < n; ++k) if (all_[size_t(k)].get() == focus_) i = k;
        for (int k = 0; k < n; ++k) {
            i = i < 0 && shift ? n - 1 : (i + (shift ? n - 1 : 1)) % n;
            Control* c = all_[size_t(i)].get();
            if (c->visible && c->enabled && c->takes_focus()) { focus_ = c; return true; }
        }
        return true;
    }
    return focus_ && focus_->visible && focus_->enabled && focus_->key(vk);
}
