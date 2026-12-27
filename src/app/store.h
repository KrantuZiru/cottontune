// Everything the app remembers between launches.
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include "dsp/params.h"

struct Mic {
    std::string id, name;
    float gain_db = 0;
    bool operator==(const Mic&) const = default;
};

struct Voice {
    std::string path, name;
    int pitch = 0;                         // semitones
    bool range = false;                    // follow the real voice between two notes instead: E3 and G4, where most women talk
    int low = 52, high = 67;
    bool operator==(const Voice&) const = default;
};

using Values = std::map<P, float>;

struct Sound {
    int polish = 0, tune = 0, space = 0;   // 0..100
    Values extra;                          // settings beyond the three sliders
    bool uncapped = false;                 // full autotune even without a key
    bool operator==(const Sound&) const = default;
};

// The pages. Some share a tab, and have tabs of their own inside it: see top_of. Saved as numbers, so new ones go at the end.
enum class Panel { sounds, adjust, voices, pitch, devices, about, options, clean, effects, special };
inline Panel top_of(Panel p) {                 // the first page of its tab
    if (p == Panel::clean || p == Panel::effects || p == Panel::special) return Panel::adjust;
    if (p == Panel::options || p == Panel::about) return Panel::devices;
    return p;
}

struct Settings {
    std::vector<Mic> mics;                 // in order of preference
    std::string cable, monitor;            // device ids
    float monitor_gain_db = -6;
    bool low_delay = false, on = false, bypass = false;
    std::string sound = "Polished";
    int polish = -1, tune = -1, space = -1;   // moved sliders; -1 = as the sound has it
    Values edits;                          // changes made under Adjust
    std::map<std::string, Sound> mine;
    int key_root = -1, key_minor = 0;
    float zoom = 1;                        // of the window, on top of the monitor's own scale
    int width = 0;                         // of the window, in units (0 = the usual width)
    bool placed = false;                   // the window has been somewhere: its top left corner, in screen pixels
    int x = 0, y = 0;
    bool on_top = false, shortcuts = false;
    std::vector<Voice> voices;
    std::string voice;                     // path of the one in use; "" = Off, your own voice
    bool voice_smooth = false;             // "Smoother words"
    bool voice_only = true;                // "Ignore noises"
    int voice_speed = 0;                   // 0 Quick, 1 Balanced, 2 Steady
    Panel panel = Panel::sounds;                  // the page that is open
    bool guide_done = false;               // the first-time guide has been seen
    bool old_look = false, segoe = false, headphone_note_seen = false;
    bool operator==(const Settings&) const = default;
};

Settings load(const std::filesystem::path& folder, bool* unreadable = nullptr);   // unreadable: it exists but is locked
void bring_along(const std::filesystem::path& old_folder, const std::filesystem::path& folder);      // copies the settings of the app under its old name, once
bool keep_copy(const std::filesystem::path& folder);        // settings.ini -> settings.bad.ini
bool save(const std::filesystem::path& folder, const Settings&);
