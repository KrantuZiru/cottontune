#include "app/model.h"
#include "app/sounds.h"
#include "dsp/pitch.h"
#include <windows.h>
#include <algorithm>

namespace {
constexpr float FALL_DB = 1.2f;       // how fast the meters drop each tick
constexpr auto SAVE_AFTER = std::chrono::seconds(1);

std::optional<Device> find(const std::vector<Device>& list, const std::string& id) {
    for (auto& d : list) if (d.id == id) return d;
    return std::nullopt;
}
// "Headset Earphone (ACME ...)" -> "ACME ...", which is how people know it
std::string short_name(const std::string& n) {
    const auto a = n.find(" ("), b = n.rfind(')');
    return a != n.npos && b != n.npos && b > a + 2 ? n.substr(a + 2, b - a - 2) : n;
}
}

AppModel::AppModel(Engine& e, std::filesystem::path folder, std::filesystem::path voice_folder, VoiceOpener open_voice, PartAdder::Source parts)
    : engine_(e), folder_(std::move(folder)), voice_folder_(std::move(voice_folder)), open_voice_(std::move(open_voice)), adder_(voice_folder_, std::move(parts)), s_(load(folder_, &unreadable_)) {
    std::error_code e1, e2;
    can_change_voice_ = !voice_folder_.empty() && std::filesystem::exists(voice_folder_ / "onnxruntime.dll", e1) &&
                        std::filesystem::exists(voice_folder_ / "contentvec.bin", e2);
    hsvc_ = can_change_voice_ ? hsvc_parts(voice_folder_) : HsvcParts::none;
    if (!s_.voice.empty()) s_.bypass = false;         // or the real voice would go out the moment the app opens
    auto& p = engine_.params;
    p.set(P::mute, 0);
    p.set(P::monitor_on, 0);
    p.set(P::bypass, s_.bypass);
    p.set(P::monitor_low_delay, s_.low_delay);
    p.set(P::monitor_gain_db, s_.monitor_gain_db);
    apply();
    use_voice();
    refresh();
    if (unreadable_) say("Your settings could not be read, so the app started fresh. The old ones are kept in settings.bad.ini.");
    if (s_.on) engine_.start();
}
AppModel::~AppModel() { if (dirty_) save_now(); }

void AppModel::save_now() {
    static const std::string FAILED = "Your settings could not be saved. Trying again...";
    last_change_ = std::chrono::steady_clock::now();
    if (unreadable_) {                    // never save over a file we could not read before copying it
        if (!keep_copy(folder_)) return;
        unreadable_ = false;
    }
    dirty_ = !save(folder_, s_);
    if (dirty_) tell(FAILED);
    else if (message_ == FAILED) tell("");
}

void AppModel::refresh() {
    const auto ins = engine_.devices(false), outs = engine_.devices(true);
    mics_ = usable(ins);
    cables_.clear();
    for (auto& d : outs) if (is_cable(d)) cables_.push_back(d);
    for (auto& d : outs) if (!is_cable(d)) cables_.push_back(d);
    const auto had_mic = mic_;
    const auto had_monitor = monitor_;

    mic_ = pick_mic(s_.mics, ins);
    cable_ = pick_cable(s_.cable, outs);
    monitors_.clear();
    for (auto& d : usable(outs)) if (!cable_ || d.id != cable_->id) monitors_.push_back(d);
    if (!s_.monitor.empty()) monitor_ = find(monitors_, s_.monitor);
    else {                                // not chosen yet: a headset is the safest guess
        const auto it = std::find_if(monitors_.begin(), monitors_.end(), [](auto& d) { return d.name.find("Head") != std::string::npos; });
        monitor_ = it != monitors_.end() ? std::optional(*it) : std::nullopt;
    }

    if (monitoring() && had_monitor && (!monitor_ || monitor_->id != had_monitor->id) && !find(outs, had_monitor->id)) {
        engine_.params.set(P::monitor_on, 0);
        say(short_name(had_monitor->name) + " disconnected. Hear myself is off.");
    }
    float gain = 0;
    if (mic_) for (auto& m : s_.mics) if (m.id == mic_->id || m.name == mic_->name) { gain = m.gain_db; break; }
    engine_.route(mic_ ? mic_->id : "", cable_ ? cable_->id : "", monitor_ ? monitor_->id : "", gain);

    if (mic_ && had_mic && had_mic->id != mic_->id)
        say(!find(ins, had_mic->id) ? had_mic->name + " disconnected. Now using " + mic_->name + "." : mic_->name + " is connected. Using it again.");
    tell(!mic_ ? "No microphone is connected."
         : !error_.empty() ? error_
         : !cable_ ? "VB-CABLE was not found, so other programs can't hear you. Hear myself still works." : "");
}

void AppModel::set_on(bool on) {
    s_.on = on;
    changed();
    if (on) engine_.start(); else engine_.stop();
}
void AppModel::set_bypass(bool on) { s_.bypass = on; engine_.params.set(P::bypass, on); changed(); }
void AppModel::set_mute(bool on) { engine_.params.set(P::mute, on); }
void AppModel::set_monitor(bool on) {
    if (on && !monitor_) { say("Choose your headset under Settings first."); return; }
    if (on && s_.monitor != monitor_->id) { s_.monitor = monitor_->id; changed(); }
    engine_.params.set(P::monitor_on, on);
    if (on && !s_.headphone_note_seen) {
        s_.headphone_note_seen = true;
        changed();
        say("Use headphones for this. Through speakers, your voice goes back into the mic and can howl.");
    }
}
void AppModel::set_low_delay(bool on) { s_.low_delay = on; engine_.params.set(P::monitor_low_delay, on); changed(); }
void AppModel::set_monitor_gain(float db) {
    engine_.params.set(P::monitor_gain_db, db);
    s_.monitor_gain_db = engine_.params.get(P::monitor_gain_db);
    changed();
}

void AppModel::choose_mic(const std::string& id) {
    const auto d = find(mics_, id);
    if (!d) return;
    prefer(s_.mics, *d);
    mic_ = d;                             // chosen on purpose, so no "switched" message
    brief_left_ = 0;
    error_.clear();
    changed();
    refresh();
}
void AppModel::choose_cable(const std::string& id) {
    if (!find(cables_, id)) return;
    if (id == s_.monitor) { s_.monitor.clear(); set_monitor(false); }
    s_.cable = id;
    brief_left_ = 0;
    error_.clear();
    changed();
    refresh();
}
void AppModel::choose_monitor(const std::string& id) {
    if (!find(monitors_, id)) return;
    s_.monitor = id;
    brief_left_ = 0;
    error_.clear();
    changed();
    refresh();
}
void AppModel::set_look(bool old_look, bool segoe) { s_.old_look = old_look; s_.segoe = segoe; changed(); }

void AppModel::set_size(float zoom, int width) {
    s_.zoom = std::clamp(zoom, 0.5f, 3.0f);
    s_.width = width;
    changed();
}
void AppModel::set_place(int x, int y) {
    if (s_.placed && s_.x == x && s_.y == y) return;
    s_.placed = true;
    s_.x = x;
    s_.y = y;
    changed();
}
void AppModel::set_on_top(bool on) { s_.on_top = on; changed(); }
void AppModel::set_shortcuts(bool on) { s_.shortcuts = on; changed(); }
void AppModel::use_autostart(AutoStart a) { autostart_ = std::move(a); autostarts_ = autostart_.on(); }
void AppModel::set_autostart(bool on) {
    if (!autostart_.set(on)) say("Windows didn't allow that change.");
    autostarts_ = autostart_.on();
}
void AppModel::refuse_shortcut(const std::string& keys) { say("Another program already uses " + keys + ", so that shortcut doesn't work here."); }
std::string AppModel::title() const { return std::string(muted() ? "Muted - " : s_.bypass ? "Real voice - " : "") + "Cottontune"; }

void AppModel::look_out() {
    const bool running = s_.on && mic_ && status_.state == Status::running;
    const float raw = status_.in_db - engine_.params.get(P::input_gain_db);       // as the mic gives it
    nothing_ = running && (raw < -85 || status_.in_db <= -100) ? nothing_ + 1 : 0;
    if (!running || !muted()) unheard_ = 0;
    else if (status_.in_db > -30) unheard_ = std::min(unheard_ + 1, 120);          // a word or two, then it stays a while
    else unheard_ = std::max(unheard_ - 1, 0);
    warning_ = unheard_ > 30 ? "You're muted, so nobody hears this. Press MUTED to be heard again."
               : nothing_ > 300 ? "No sound from " + mic_->name + ". If you're singing, check that it isn't muted or switched off." : "";
}
void AppModel::set_panel(Panel p) { s_.panel = p; changed(); }
void AppModel::set_guide(bool open) { s_.guide_done = !open; changed(); }
bool AppModel::has_cable() const { return pick_cable("", cables_).has_value(); }

void AppModel::apply() {
    Resolved r = resolve(chosen(s_), s_.edits, s_.key_root, s_.key_minor);
    for (auto& [p, v] : r.values) engine_.params.set(p, v);
    values_ = std::move(r.values);
    note_ = std::move(r.note);
}
void AppModel::choose_sound(const std::string& name) { ::choose_sound(s_, name); apply(); changed(); }
void AppModel::set_polish(int v) { move_slider(s_, &Settings::polish, v); apply(); changed(); }
void AppModel::set_tune(int v) { move_slider(s_, &Settings::tune, v); apply(); changed(); }
void AppModel::set_space(int v) { move_slider(s_, &Settings::space, v); apply(); changed(); }
void AppModel::edit(P p, float v) { s_.edits[p] = std::clamp(v, info(p).min, info(p).max); apply(); changed(); }
void AppModel::set_key(int root, bool minor) { s_.key_root = std::clamp(root, -1, 11); s_.key_minor = minor; apply(); changed(); }
bool AppModel::edited() const { return ::edited(s_); }

// ---- changing the voice ----
namespace {
std::string to_text(const std::filesystem::path& p) {
    const std::wstring w = p.wstring();
    std::string s(size_t(WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr);
    return s;
}
std::filesystem::path to_path(const std::string& s) {
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}
bool same_file(const std::string& a, const std::string& b) {
    return CompareStringOrdinal(to_path(a).c_str(), -1, to_path(b).c_str(), -1, TRUE) == CSTR_EQUAL;
}
std::string shortened(std::string s, size_t most) {
    if (s.size() <= most) return s;
    while (most > 0 && (static_cast<unsigned char>(s[most]) & 0xC0) == 0x80) --most;       // not in the middle of a letter
    return s.substr(0, most) + "...";
}
}

void AppModel::set_pitch_of(const Voice& v) {
    engine_.params.set(P::voice_pitch, float(v.pitch));
    engine_.params.set(P::voice_low, float(v.low));
    engine_.params.set(P::voice_high, float(v.high));
    engine_.params.set(P::voice_range, v.range);
}
void AppModel::use_voice() {
    const auto it = std::find_if(s_.voices.begin(), s_.voices.end(), [&](auto& v) { return v.path == s_.voice; });
    engine_.params.set(P::voice_speed, float(s_.voice_speed));
    engine_.params.set(P::voice_smooth, s_.voice_smooth);
    engine_.params.set(P::voice_only, s_.voice_only);
    set_pitch_of(it != s_.voices.end() ? *it : Voice{});
    if (s_.voice.empty()) engine_.voice().clear();
    else if (can_change_voice_) engine_.voice().choose(open_voice_(to_path(s_.voice), voice_folder_));
    else engine_.voice().choose([](int) -> std::unique_ptr<Converter> {
        throw std::runtime_error("the \"voice\" folder is missing. Put it back next to Cottontune.exe, then open the app again.");
    });
}
void AppModel::load_voice(const std::filesystem::path& pth) {
    if (!can_change_voice_ || pth.empty()) return;
    std::error_code e;
    const auto whole = std::filesystem::absolute(pth, e);
    const std::string path = to_text(e ? pth : whole);
    const auto it = std::find_if(s_.voices.begin(), s_.voices.end(), [&](auto& v) { return same_file(v.path, path); });
    if (it != s_.voices.end()) { choose_voice(it->path); return; }
    s_.voices.push_back({path, to_text(pth.stem()), 0});
    choose_voice(path);
}
void AppModel::add_hsvc_parts() {
    if (hsvc_ != HsvcParts::missing || adder_.busy()) return;
    was_adding_ = true;
    adder_.start();
}
std::string AppModel::parts_text() const {
    if (adder_.busy()) return adder_.text();
    if (const std::string e = adder_.error(); !e.empty()) return e;
    return "For HSVC voices the app needs 560 MB more, once, from Hugging Face. RVC voices work without it.";
}
void AppModel::choose_voice(const std::string& path) {
    const bool known = std::any_of(s_.voices.begin(), s_.voices.end(), [&](auto& v) { return v.path == path; });
    if (!path.empty() && (!known || !can_change_voice_)) return;
    if (path == s_.voice && (path.empty() || voice_state() != VoiceStage::failed)) return;
    s_.voice = path;
    use_voice();
    changed();
}
void AppModel::remove_voice(std::string path) {
    if (path == s_.voice) choose_voice("");
    std::erase_if(s_.voices, [&](auto& v) { return v.path == path; });
    changed();
}
void AppModel::set_voice_pitch(int semitones) {
    change_voice([&](Voice& v) { v.pitch = std::clamp(semitones, -24, 24); });
}
void AppModel::set_voice_range(bool on) { change_voice([&](Voice& v) { v.range = on; }); }
void AppModel::set_voice_notes(int low, int high) { change_voice([&](Voice& v) { v.low = low; v.high = high; }); }
void AppModel::change_voice(const std::function<void(Voice&)>& change) {
    for (auto& v : s_.voices) if (v.path == s_.voice) {
        change(v);
        set_pitch_of(v);
        changed();
    }
}
void AppModel::set_voice_speed(int speed) {
    s_.voice_speed = std::clamp(speed, 0, 2);
    engine_.params.set(P::voice_speed, float(s_.voice_speed));         // a chosen voice is loaded again for it
    changed();
}
void AppModel::set_voice_smooth(bool on) {
    s_.voice_smooth = on;
    engine_.params.set(P::voice_smooth, on);                           // loaded again for this, too
    changed();
}
void AppModel::set_voice_only(bool on) {
    s_.voice_only = on;
    engine_.params.set(P::voice_only, on);
    changed();
}
std::string AppModel::voice_text() const {
    if (s_.voice.empty()) {
        if (!can_change_voice_) return "This is the small version, without the voice changer. Get the \"voice-changer\" download from the GitHub page, unpack it, and use that one instead. Your settings stay.";
        return s_.voices.empty() ? std::string("Your own voice. Press Load voice to use an RVC ") + (hsvc_ == HsvcParts::ready ? "or HSVC " : "") + "voice file (.pth) instead." : "Your own voice. Choose another one next to Voice to sing in that one instead.";
    }
    switch (voice_state()) {
        case VoiceStage::loading: return "Loading voice... It takes a few seconds.";
        case VoiceStage::failed: return "Not working: " + shortened(engine_.voice().error(), 190);
        default: return s_.bypass ? "Ready, but others hear your real voice while MY REAL VOICE is on." : "Ready. Others hear this voice instead of your own.";
    }
}

namespace { const char* const NAME_REFUSED = "Choose another name. It can't be empty, or the same as another sound."; }
bool AppModel::save_sound(const std::string& name) {
    const auto saved = save_mine(s_, name, chosen(s_), s_.edits);
    if (!saved) { say(NAME_REFUSED); return false; }
    choose_sound(*saved);
    say("Saved \"" + *saved + "\".", 150);
    return true;
}
bool AppModel::rename_sound(const std::string& old, const std::string& name) {
    if (!rename_mine(s_, old, name)) { say(NAME_REFUSED); return false; }
    changed();
    return true;
}
void AppModel::delete_sound(const std::string& name) { delete_mine(s_, name); apply(); changed(); }

void AppModel::begin_set_level() {
    if (!s_.on || !mic_) { say(mic_ ? "Press TURN ON first." : "No microphone is connected.", 150); return; }
    listening_ = 150;
    listening_to_ = mic_->id;
    heard_.clear();
}
void AppModel::listen() {
    if (listening_ == 0) return;
    if (!mic_ || mic_->id != listening_to_ || !s_.on) { listening_ = 0; brief_left_ = 0; return; }
    heard_.push_back(status_.in_db - engine_.params.get(P::input_gain_db));      // as the mic gives it
    if (--listening_ > 0) {
        say("Sing now, as loud as you usually do... " + std::to_string(listening_ / 30 + 1), 2);
        return;
    }
    std::sort(heard_.begin(), heard_.end());
    const float top = heard_[heard_.size() * 95 / 100];                          // so one bump doesn't decide it
    if (top < -60) { say("I couldn't hear anything. Check the microphone, then try again."); return; }
    const float want = -12 - top, gain = std::clamp(want, info(P::input_gain_db).min, info(P::input_gain_db).max);
    auto it = std::find_if(s_.mics.begin(), s_.mics.end(), [&](auto& m) { return m.id == mic_->id; });
    if (it == s_.mics.end()) it = std::find_if(s_.mics.begin(), s_.mics.end(), [&](auto& m) { return m.name == mic_->name; });
    if (it == s_.mics.end()) it = s_.mics.insert(it, Mic{mic_->id, mic_->name, 0});
    it->gain_db = gain;
    refresh();
    changed();
    say(want > gain ? "Your mic is very quiet. Move closer, or turn it up in Windows, then try again." : "Mic level set.", 240);
}

void AppModel::tick() {
    status_ = engine_.status();
    if (brief_left_ > 0) --brief_left_;
    if (was_adding_ && !adder_.busy()) {
        was_adding_ = false;
        hsvc_ = hsvc_parts(voice_folder_);
        if (hsvc_ == HsvcParts::ready) {
            say("Done. HSVC voices work now too.");
            if (!s_.voice.empty() && voice_state() == VoiceStage::failed) use_voice();      // it may have waited for this
        }
    }
    listen();
    const bool silent = !s_.voice.empty() && voice_state() != VoiceStage::ready && !s_.bypass;      // the new voice isn't there
    for (const auto [before, after] : engine_.sung()) {
        const float heard = silent ? 0 : after;
        tuned_watch_.push(heard);
        tuned_trail_.push_back(heard > 0 ? hz_to_midi(heard) : 0.0f);
        watch_.push(before);
        trail_.push_back(before > 0 ? hz_to_midi(before) : 0.0f);
        ++sung_count_;
    }
    for (auto* t : {&trail_, &tuned_trail_}) if (t->size() > 1000) t->erase(t->begin(), t->end() - 900);
    hear_song();
    in_level_ = std::max(status_.in_db, std::max(-100.0f, in_level_ - FALL_DB));
    out_level_ = std::max(status_.out_db, std::max(-100.0f, out_level_ - FALL_DB));
    bool look = false;
    if (!error_.empty() && status_.state != Status::recovering) { error_.clear(); look = true; }
    for (auto& e : engine_.events()) {
        if (e.kind == Event::devices) look = true;
        else if (e.kind == Event::lost && e.role == Event::monitor) {
            say("Your headset disconnected. Hear myself is off.");
            look = true;
        } else if (e.kind == Event::lost) look = true;
        else if (e.kind == Event::error) {
            const auto& d = e.role == Event::mic ? mic_ : e.role == Event::cable ? cable_ : monitor_;
            const std::string text = (d ? d->name : std::string("A device")) + " could not be opened: " + e.text + ".";
            if (e.role == Event::monitor) say(text);        // the voice still goes out
            else error_ = text;
            look = true;
        }
    }
    if (++look_again_ >= 60) {                        // every two seconds
        look_again_ = 0;
        autostarts_ = autostart_.on();                // it can be switched off in Task Manager
    }
    if (look) refresh();
    look_out();
    if (dirty_ && std::chrono::steady_clock::now() - last_change_ > SAVE_AFTER) save_now();
}

SingleInstance::SingleInstance(const wchar_t* name) : handle_(CreateMutexW(nullptr, FALSE, name)), first_(handle_ && GetLastError() != ERROR_ALREADY_EXISTS) {}
SingleInstance::~SingleInstance() { if (handle_) CloseHandle(handle_); }

// ---- finding a song's key ----
namespace {
constexpr int TICKS = 30;                             // about this many a second
constexpr float ENOUGH_S = 20, MOST_S = 30;           // of music

std::string lower(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
bool plays_music(const Program& p) {                  // the likeliest place for a song
    static const char* const KNOWN[] = {"spotify", "chrome", "edge", "firefox", "opera", "brave", "vivaldi", "vlc", "foobar", "winamp",
                                        "itunes", "apple music", "youtube", "tidal", "deezer", "musicbee", "aimp", "media player", "audacity"};
    const std::string n = lower(p.name);
    return std::any_of(std::begin(KNOWN), std::end(KNOWN), [&](auto k) { return n.find(k) != std::string::npos; });
}
std::string key_name(int root, int minor) {
    static const char* const NAMES[] = {"C", "C# / Db", "D", "D# / Eb", "E", "F", "F# / Gb", "G", "G# / Ab", "A", "A# / Bb", "B"};
    return std::string(NAMES[root]) + (minor ? " minor" : " major");
}
}

void AppModel::look_for_programs() {
    programs_ = engine_.programs();
    std::sort(programs_.begin(), programs_.end(), [](auto& a, auto& b) {
        const bool x = plays_music(a), y = plays_music(b);
        return x != y ? x : lower(a.name) < lower(b.name);
    });
    programs_.push_back({"", "Everything on this PC"});
    const auto it = std::find_if(programs_.begin(), programs_.end(), [&](auto& p) { return p.name == wanted_program_; });
    program_ = it != programs_.end() ? *it : programs_.front();
}
void AppModel::choose_program(const std::string& id) {
    for (auto& p : programs_) if (p.id == id) {
        if (song_ == listening && p != program_) end_song("");
        program_ = p;
        wanted_program_ = p.name;
        return;
    }
}
void AppModel::listen_to_song() {
    if (song_ == listening) { end_song(""); return; }
    look_for_programs();
    finder_ = {};
    guess_ = {};
    song_ticks_ = 0;
    std::string why;
    if (!engine_.hear(program_.id, why)) { end_song("Couldn't listen to " + program_.name + ": " + why + "."); return; }
    song_ = listening;
    song_text_ = "Listening to " + program_.name + "...";
}
void AppModel::end_song(std::string text) {
    engine_.stop_hearing();
    song_ = guess_.root >= 0 ? done : idle;
    song_text_ = std::move(text);
}
void AppModel::hear_song() {
    if (song_ != listening) return;
    const auto sound = engine_.song();
    finder_.push(sound.data(), int(sound.size()));
    const float heard = finder_.heard();
    if (!engine_.hearing()) { end_song(program_.name + " was closed."); return; }
    ++song_ticks_;
    if (heard == 0 && song_ticks_ > 10 * TICKS) {
        end_song("No sound from " + program_.name + ". Play the song first, then try again.");
        return;
    }
    const KeyGuess now = finder_.guess();
    if (heard < MOST_S && !(heard >= ENOUGH_S && now.sure > 0.66f) && song_ticks_ < 60 * TICKS) {
        song_text_ = "Listening to " + program_.name + "... " + std::to_string(int(heard)) + " s";
        if (heard >= 8 && now.root >= 0) song_text_ += ". So far: " + key_name(now.root, now.minor);
        return;
    }
    if (heard >= 8) guess_ = now;
    if (guess_.root < 0) { end_song("Couldn't tell the key. Try a part with more music and less talking."); return; }
    const std::string name = key_name(guess_.root, guess_.minor);
    end_song(guess_.sure > 0.66f ? "Sounds like " + name + ", very sure." : guess_.sure > 0.33f ? "Sounds like " + name + ", fairly sure."
                                 : "Maybe " + name + ", but I'm not sure. Try another part of the song.");
}
void AppModel::use_song_key() {
    if (!song_key_known()) return;
    set_key(guess_.root, guess_.minor);
    song_ = idle;
    song_text_ = "Autotune now keeps to " + key_name(guess_.root, guess_.minor) + ".";
}
