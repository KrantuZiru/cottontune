// What every control in the window does. Has no window code, so tests can drive it directly.
#pragma once
#include <chrono>
#include <functional>
#include <optional>
#include "app/autostart.h"
#include "app/part_adder.h"
#include "app/routes.h"
#include "app/store.h"
#include "audio/engine.h"
#include "dsp/key.h"
#include "dsp/steady.h"
#include "voice/model.h"

class AppModel {
public:
    using VoiceOpener = std::function<VoiceStage::Loader(std::filesystem::path pth, std::filesystem::path voice_folder)>;
    // voice_folder holds what changing the voice needs. Without it, that part is switched off.
    AppModel(Engine&, std::filesystem::path folder, std::filesystem::path voice_folder = {}, VoiceOpener = voice_from, PartAdder::Source = the_internet());
    ~AppModel();                                      // saves

    void set_on(bool);
    void set_bypass(bool);
    void set_mute(bool);
    void set_monitor(bool);
    void set_low_delay(bool);
    void set_monitor_gain(float db);
    void choose_mic(const std::string& id);
    void choose_cable(const std::string& id);
    void choose_monitor(const std::string& id);
    void set_look(bool old_look, bool segoe);
    void set_panel(Panel);
    void set_guide(bool open);
    bool guide() const { return !s_.guide_done; }                        // the first-time guide is showing
    bool has_cable() const;                                              // VB-CABLE is installed
    void set_size(float zoom, int width);                   // of the window

    void set_place(int x, int y);                                        // of the window
    void set_on_top(bool);
    void set_shortcuts(bool);
    void use_autostart(AutoStart);                    // without it, starting with Windows can't be chosen
    bool can_autostart() const { return !autostart_.command.empty(); }
    bool autostarts() const { return autostarts_; }
    void set_autostart(bool);
    void refuse_shortcut(const std::string& keys);    // another program has them
    std::string title() const;                        // of the window, so the taskbar shows it too
    std::string warning() const { return warning_; }  // something to look at, while nothing else is wrong

    void choose_sound(const std::string& name);
    void set_polish(int);
    void set_tune(int);
    void set_space(int);
    void edit(P, float);                              // one setting under Adjust
    void set_key(int root, bool minor);               // root -1 = don't know
    bool save_sound(const std::string& name);         // the sound as it is now; false if the name can't be used
    bool rename_sound(const std::string& old, const std::string& name);
    void delete_sound(const std::string& name);
    bool edited() const;
    const Values& values() const { return values_; }  // what every effect is set to
    std::string note() const { return note_; }        // about the sound and key
    const SungNote& sung() const { return watch_.now(); }                // what is being sung, before autotune
    const SungNote& tuned() const { return tuned_watch_.now(); }         // the same after autotune, or in the new voice
    const std::vector<float>& tuned_trail() const { return tuned_trail_; }
    const std::vector<float>& trail() const { return trail_; }           // the last pitches, 10 ms apart; 0 = none
    unsigned sung_count() const { return sung_count_; }                  // how many there have been
    void look_for_programs();                                            // which ones play sound now
    const std::vector<Program>& programs() const { return programs_; }
    std::string program_id() const { return program_.id; }
    void choose_program(const std::string& id);
    void listen_to_song();                                               // or stops listening
    bool hearing_song() const { return song_ == listening; }
    std::string song_text() const { return song_text_; }
    bool song_key_known() const { return song_ == done && guess_.root >= 0; }
    void use_song_key();
    void load_voice(const std::filesystem::path& pth);     // adds it to the list and uses it
    void choose_voice(const std::string& path);       // "" = Off. Choosing one that failed tries again
    void remove_voice(std::string path);              // from the list; the file stays
    void set_voice_pitch(int semitones);              // of the voice in use
    void set_voice_range(bool);                       // Range or Fixed, for the voice in use
    void set_voice_notes(int low, int high);
    void set_voice_speed(int);
    void set_voice_smooth(bool);                      // lets the new voice hear further ahead, for more delay
    void set_voice_only(bool);                        // leaves clicks and bumps out of the new voice
    bool can_change_voice() const { return can_change_voice_; }          // false: the voice folder is missing
    HsvcParts hsvc() const { return hsvc_; }                             // what HSVC voices need, besides what RVC ones do
    void add_hsvc_parts();                                               // fetches what is missing, in the background
    void stop_adding_parts() { adder_.stop(); }
    bool adding_parts() const { return adder_.busy(); }
    std::string parts_text() const;
    VoiceStage::State voice_state() const { return engine_.voice().state(); }
    int late_chunks() const { return engine_.voice().late_chunks(); }    // short gaps in the new voice so far
    std::string voice_text() const;                   // how the voice is doing
    void begin_set_level();                           // listens for five seconds, then sets this mic's level
    void flush() { if (dirty_) save_now(); }          // saves now instead of in a moment
    void tick();                                      // about 30 times a second

    const Settings& settings() const { return s_; }
    bool muted() const { return engine_.params.on(P::mute); }
    bool monitoring() const { return engine_.params.on(P::monitor_on); }
    const std::vector<Device>& mics() const { return mics_; }            // for the lists in the window
    const std::vector<Device>& cables() const { return cables_; }
    const std::vector<Device>& monitors() const { return monitors_; }
    std::string mic_id() const { return mic_ ? mic_->id : ""; }          // in use now
    std::string cable_id() const { return cable_ ? cable_->id : ""; }
    std::string monitor_id() const { return monitor_ ? monitor_->id : ""; }
    std::string message() const { return brief_left_ > 0 ? brief_ : !message_.empty() ? message_ : warning_; }
    bool urgent() const { return brief_left_ > 0; }                      // the message is news
    float in_level() const { return in_level_; }                         // dB, falling slowly like a meter
    float out_level() const { return out_level_; }
    Status status() const { return status_; }

private:
    void refresh();                                   // look at the devices again and choose
    void changed() { dirty_ = true; last_change_ = std::chrono::steady_clock::now(); }
    void save_now();
    void apply();                                     // sends the sound to the engine
    void listen();                                    // one step of setting the level
    void tell(std::string text) {                     // stays until the next one
        if (!text.empty() && text != message_) brief_left_ = 0;
        message_ = std::move(text);
    }
    void say(std::string text, int ticks = 450) { brief_ = std::move(text); brief_left_ = ticks; }   // goes after 15 s

    AutoStart autostart_;
    bool autostarts_ = false;
    int look_again_ = 0;                              // ticks

    void look_out();                                  // for a mic without sound, and singing while muted
    std::string warning_;
    int nothing_ = 0, unheard_ = 0;                   // ticks

    void hear_song();                                 // one step of finding the key
    void end_song(std::string text);

    void change_voice(const std::function<void(Voice&)>&);           // the one in use
    void set_pitch_of(const Voice&);
    void use_voice();                                 // starts the voice in the settings, or stops it

    Engine& engine_;
    std::filesystem::path folder_, voice_folder_;
    VoiceOpener open_voice_;
    bool can_change_voice_ = false, was_adding_ = false;
    PartAdder adder_;
    HsvcParts hsvc_ = HsvcParts::none;
    bool unreadable_ = false;                         // the settings file is there but was locked
    Settings s_;
    std::vector<Device> mics_, cables_, monitors_;
    std::optional<Device> mic_, cable_, monitor_;
    std::string message_, brief_, note_, error_;
    int brief_left_ = 0, listening_ = 0;              // ticks left
    std::string listening_to_;
    std::vector<float> heard_;
    Values values_;
    Status status_;
    float in_level_ = -100, out_level_ = -100;
    NoteWatch watch_, tuned_watch_{0.7f};             // tuned notes don't stray, so one key away is another note
    std::vector<float> trail_, tuned_trail_;
    unsigned sung_count_ = 0;
    enum { idle, listening, done } song_ = idle;
    std::vector<Program> programs_;
    Program program_;                                 // chosen
    std::string wanted_program_;                      // the name picked by hand, for when it comes back
    KeyFinder finder_;
    KeyGuess guess_;
    int song_ticks_ = 0;
    std::string song_text_;
    bool dirty_ = false;
    std::chrono::steady_clock::time_point last_change_{};
};

// Only one copy may run, or the voice would be sent twice.
class SingleInstance {
public:
    explicit SingleInstance(const wchar_t* name);
    ~SingleInstance();
    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;
    bool first() const { return first_; }
private:
    void* handle_;
    bool first_;
};
