#include "app/sounds.h"
#include <algorithm>
#include <cctype>

namespace {
constexpr int GENTLE = 50;                 // the most Tune gives without a key
const char *const SING = "Sing", *const AUTOTUNE = "Autotune", *const SPACE = "Space", *const LAYERS = "Layers", *const FUN = "Fun", *const TALK = "Talk";
constexpr float OCTAVE_INSTEAD = 0.35f;    // stands in for harmonies without a key

std::string trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == s.npos ? "" : s.substr(a, b - a + 1);
}
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool allowed(const std::string& name) {
    if (name.empty()) return false;
    for (auto& b : built_in()) if (lower(b.name) == lower(name)) return false;
    return true;
}
void put(Values& into, const Values& from) { for (auto& [p, v] : from) into[p] = v; }
void drop(Values& from, const Values& group) { for (auto& [p, _] : group) from.erase(p); }
}

const std::vector<Preset>& built_in() {
    using enum P;
    // name, what it does, {Polish, Tune, Space, the rest, full autotune even without a key}
    static const std::vector<Preset> all = {
        {SING, "Natural", "Your own voice, cleaned up and evened out.", {35, 0, 10, {}, false}},
        {SING, "Polished", "Fuller and clearer, with gentle autotune and a small room.", {60, 35, 25, {}, false}},
        {SING, "Pop", "Bright and even, close to the listener.", {75, 50, 20, {{layers_on, 1}, {doubles, 0.2f}, {eq_high, 4}}, false}},
        {SING, "Ballad", "Warm, with a long, soft reverb.", {50, 30, 60, {{eq_high, 1}, {warmth_amount, 0.4f}, {reverb_size, 0.8f}}, false}},
        {SING, "Airy", "Light and breathy, with extra sparkle.", {45, 25, 40, {{eq_low, -4}, {eq_high, 7}, {warmth_on, 0}, {layers_on, 1}, {doubles, 0.25f}}, false}},
        {SING, "Acoustic", "Barely touched, in a small room.", {25, 15, 18, {{reverb_size, 0.3f}}, false}},
        {SING, "Rock", "Gritty and loud, with a short echo.", {75, 20, 20, {{warmth_amount, 0.9f}, {comp_amount, 0.8f}, {echo_on, 1}, {echo_ms, 110}, {echo_repeat, 0.1f}, {echo_mix, 0.15f}}, false}},
        {SING, "R&B", "Smooth and warm, with soft doubles.", {60, 45, 35, {{eq_low, 1}, {eq_high, 1.5f}, {warmth_amount, 0.45f}, {layers_on, 1}, {doubles, 0.3f}}, false}},
        {SING, "Rap", "Dry, punchy and up front. No autotune.", {85, 0, 0, {{comp_amount, 0.8f}, {warmth_amount, 0.45f}}, false}},

        {AUTOTUNE, "Gentle", "Nudges you onto the note.", {50, 25, 20, {}, false}},
        {AUTOTUNE, "Radio pop", "Clearly tuned, but still natural.", {70, 50, 25, {{layers_on, 1}, {doubles, 0.2f}}, false}},
        {AUTOTUNE, "Hard tune", "Fast, obvious autotune with a short echo.", {65, 100, 30, {{echo_on, 1}, {echo_ms, 120}, {echo_repeat, 0.15f}}, true}},
        {AUTOTUNE, "Robotic", "Snaps to every note, with thick doubles.", {70, 100, 10, {{layers_on, 1}, {doubles, 0.4f}}, true}},
        {AUTOTUNE, "Trap", "Hard tune with a dark, repeating echo.", {70, 100, 35, {{eq_high, 0}, {eq_low, 1}, {echo_on, 1}, {echo_ms, 340}, {echo_repeat, 0.4f}, {echo_mix, 0.2f}}, true}},
        {AUTOTUNE, "Dream tune", "Hard tune floating in a lot of reverb.", {60, 100, 80, {{echo_on, 1}, {echo_ms, 420}, {echo_repeat, 0.35f}, {layers_on, 1}, {doubles, 0.3f}}, true}},

        {SPACE, "Small room", "A little space around you.", {45, 15, 35, {{reverb_size, 0.1f}}, false}},
        {SPACE, "Bathroom", "Short, bright and bouncy.", {35, 0, 60, {{reverb_size, 0.12f}, {reverb_mix, 0.4f}, {eq_high, 5}}, false}},
        {SPACE, "Concert hall", "Big and smooth.", {50, 20, 65, {{reverb_size, 0.75f}}, false}},
        {SPACE, "Cathedral", "Huge, with a very long tail.", {45, 20, 100, {{reverb_size, 1}, {reverb_mix, 0.5f}}, false}},
        {SPACE, "Slapback", "One quick echo, like old rock and roll.", {55, 15, 10, {{echo_on, 1}, {echo_ms, 115}, {echo_repeat, 0.05f}, {echo_mix, 0.4f}}, false}},
        {SPACE, "Canyon", "Long echoes that keep coming back.", {40, 0, 40, {{echo_on, 1}, {echo_ms, 520}, {echo_repeat, 0.55f}, {echo_mix, 0.4f}}, false}},
        {SPACE, "Dreamy", "Long reverb, a soft echo and light doubling.", {50, 30, 75, {{echo_on, 1}, {echo_ms, 380}, {echo_repeat, 0.35f}, {layers_on, 1}, {doubles, 0.35f}}, false}},

        {LAYERS, "Doubled", "As if you sang it twice.", {55, 30, 20, {{layers_on, 1}, {doubles, 0.7f}}, false}},
        {LAYERS, "Harmony above", "Adds a voice above yours. Needs the song's key.", {55, 40, 30, {{layers_on, 1}, {harm_up, 0.55f}}, false}},
        {LAYERS, "Harmony below", "Adds a voice below yours. Needs the song's key.", {55, 40, 30, {{layers_on, 1}, {harm_down, 0.55f}}, false}},
        {LAYERS, "Big chorus", "Doubles and harmonies. Needs the song's key.", {60, 40, 45, {{layers_on, 1}, {doubles, 0.5f}, {harm_up, 0.4f}, {harm_down, 0.35f}}, false}},
        {LAYERS, "Choir", "Every layer at once, in a hall. Needs the song's key.", {50, 40, 85, {{layers_on, 1}, {doubles, 0.7f}, {harm_up, 0.5f}, {harm_down, 0.5f}, {octave, 0.3f}, {reverb_size, 0.9f}}, false}},
        {LAYERS, "Deep double", "Adds your voice an octave down.", {55, 30, 20, {{layers_on, 1}, {octave, 0.6f}}, false}},

        {FUN, "Phone call", "Thin, like a phone line.", {50, 0, 0, {{phone_on, 1}, {phone_low, 400}, {phone_high, 3000}, {phone_crunch, 0.2f}}, false}},
        {FUN, "Old radio", "Thin and a bit crunchy.", {40, 0, 15, {{phone_on, 1}, {phone_low, 500}, {phone_high, 4200}, {phone_crunch, 0.5f}}, false}},
        {FUN, "Megaphone", "Loud, thin and distorted.", {80, 0, 10, {{phone_on, 1}, {phone_low, 650}, {phone_high, 3600}, {phone_crunch, 0.9f}, {echo_on, 1}, {echo_ms, 140}, {echo_repeat, 0.2f}, {echo_mix, 0.2f}}, false}},
        {FUN, "Robot", "One flat machine note.", {60, 0, 8, {{robot_on, 1}, {robot_note, 48}, {echo_on, 1}, {echo_ms, 50}, {echo_repeat, 0.4f}, {echo_mix, 0.35f}}, false}},
        {FUN, "Monster", "Much deeper and much bigger.", {50, 0, 25, {{shift_on, 1}, {shift_keys, -7}, {shift_size, -6}}, false}},
        {FUN, "Chipmunk", "Much higher and much smaller.", {50, 0, 5, {{shift_on, 1}, {shift_keys, 9}, {shift_size, 7}}, false}},
        {FUN, "Underwater", "Muffled and wobbly.", {30, 0, 40, {{phone_on, 1}, {phone_low, 20}, {phone_high, 650}, {phone_crunch, 0}, {wobble_on, 1}, {wobble_ms, 6}, {wobble_hz, 1.2f}}, false}},
        {FUN, "Ghost", "Thin and distant, with echoes that hang around.", {40, 0, 90, {{eq_low, -9}, {eq_high, 6}, {echo_on, 1}, {echo_ms, 450}, {echo_repeat, 0.6f}, {echo_mix, 0.45f}, {wobble_on, 1}, {wobble_ms, 2}, {wobble_hz, 3}}, false}},

        {TALK, "Clear talk", "Clean and even, with no effects.", {50, 0, 0, {}, false}},
        {TALK, "Podcast", "Close, warm and full.", {70, 0, 0, {{eq_low, 3}, {warmth_amount, 0.4f}}, false}},
        {TALK, "Late-night host", "A little deeper, smooth and warm.", {70, 0, 12, {{shift_on, 1}, {shift_keys, -2}, {shift_size, -2}, {eq_low, 3}, {eq_high, 1}, {warmth_amount, 0.5f}}, false}},
        {TALK, "Announcer", "Big, with a hall behind you.", {80, 0, 55, {{eq_low, 2}, {reverb_size, 0.8f}}, false}},
    };
    return all;
}
const Preset* built_in(const std::string& name) {
    for (auto& b : built_in()) if (b.name == name) return &b;
    return nullptr;
}
bool is_built_in(const std::string& name) { return built_in(name); }

Values polish(int percent) {
    const float v = float(percent) / 100;
    return {{P::comp_on, 1}, {P::eq_on, 1}, {P::deess_on, 1}, {P::warmth_on, 1}, {P::comp_amount, 0.8f * v},
            {P::eq_low, -2 * v}, {P::eq_mid, -4 * v}, {P::eq_high, 4 * v}, {P::deess_amount, 0.7f * v}, {P::warmth_amount, 0.35f * v}};
}
Values tune(int percent) {
    const float v = float(percent) / 100;
    return {{P::tune_on, percent > 0}, {P::tune_amount, std::min(1.0f, 0.4f + 1.2f * v)}, {P::tune_ms, 250 * (1 - v) * (1 - v)}};
}
Values space(int percent) {
    const float v = float(percent) / 100;
    return {{P::reverb_on, percent > 0}, {P::reverb_mix, 0.45f * v}, {P::reverb_size, 0.3f + 0.6f * v}, {P::echo_mix, 0.25f * v}};
}

Resolved resolve(const Sound& s, const Values& edits, int root, int minor) {
    Resolved r;
    for (int i = int(P::lowcut_on); i < int(P::voice_pitch); ++i) r.values[P(i)] = PARAMS[size_t(i)].def;
    r.values[P::lowcut_on] = r.values[P::gate_on] = r.values[P::out_gate_on] = 1;
    const bool capped = root < 0 && !s.uncapped && s.tune > GENTLE;
    put(r.values, polish(s.polish));
    put(r.values, tune(capped ? GENTLE : s.tune));
    put(r.values, space(s.space));
    put(r.values, s.extra);
    put(r.values, edits);
    r.values[P::key_root] = float(root);
    r.values[P::key_minor] = float(minor);
    if (capped) r.note = "Choose your key to use the stronger half of Tune.";
    auto &up = r.values[P::harm_up], &down = r.values[P::harm_down], &octave = r.values[P::octave];
    if (root < 0 && r.values[P::layers_on] > 0 && (up > 0 || down > 0)) {
        up = down = 0;
        octave = std::max(octave, OCTAVE_INSTEAD);
        r.note = "Harmonies need your key. Until you choose one, you get an octave below instead.";
    }
    return r;
}

Sound saved_as(const Settings& s) {
    if (const Preset* b = built_in(s.sound)) return b->sound;
    const auto i = s.mine.find(s.sound);
    return i != s.mine.end() ? i->second : built_in("Polished")->sound;
}
Sound chosen(const Settings& s) {
    Sound d = saved_as(s);
    if (s.polish >= 0 && s.polish != d.polish) { d.polish = s.polish; drop(d.extra, polish(0)); }
    if (s.tune >= 0 && s.tune != d.tune) { d.tune = s.tune; drop(d.extra, tune(0)); }
    if (s.space >= 0 && s.space != d.space) { d.space = s.space; drop(d.extra, space(0)); }
    return d;
}
void choose_sound(Settings& s, const std::string& name) {
    if (!is_built_in(name) && !s.mine.contains(name)) return;
    s.sound = name;
    s.polish = s.tune = s.space = -1;
    s.edits.clear();
}
void move_slider(Settings& s, int Settings::*which, int v) {
    s.*which = std::clamp(v, 0, 100);
    drop(s.edits, which == &Settings::polish ? polish(0) : which == &Settings::tune ? tune(0) : space(0));
}
bool edited(const Settings& s) { return !s.edits.empty() || !(chosen(s) == saved_as(s)); }

std::optional<std::string> save_mine(Settings& s, std::string name, Sound d, Values edits) {
    name = trim(name);
    if (!allowed(name)) return std::nullopt;
    put(d.extra, edits);
    s.mine[name] = std::move(d);
    return name;
}
std::optional<std::string> rename_mine(Settings& s, const std::string& old, std::string name) {
    name = trim(name);
    if (!allowed(name) || !s.mine.contains(old) || (name != old && s.mine.contains(name))) return std::nullopt;
    auto node = s.mine.extract(old);
    node.key() = name;
    s.mine.insert(std::move(node));
    if (s.sound == old) s.sound = name;
    return name;
}
void delete_mine(Settings& s, const std::string& name) {
    if (!s.mine.erase(name) || s.sound != name) return;
    s.sound = "Polished";
    choose_sound(s, s.sound);
}
