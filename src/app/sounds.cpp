#include "app/sounds.h"
#include <algorithm>
#include <cctype>

namespace {
constexpr int GENTLE = 50;                 // the most Tune gives without a key
const char *const SING = "Sing", *const HIPHOP = "Hip-hop", *const POP = "Pop hits", *const ROCK = "Rock & metal", *const DANCE = "Dance", *const RETRO = "Retro",
           *const AUTOTUNE = "Autotune", *const SPACE = "Space", *const LAYERS = "Layers", *const FUN = "Fun", *const TALK = "Talk";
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

        {HIPHOP, "Boom bap", "Dry, warm and close, like nineties rap.", {80, 0, 6, {{comp_amount, 0.8f}, {warmth_amount, 0.6f}, {eq_high, 1}, {layers_on, 1}, {doubles, 0.12f}}, false}},
        {HIPHOP, "Fast rap", "Tight and crisp, so every word cuts through.", {90, 0, 0, {{comp_amount, 0.9f}, {eq_low, -3}, {eq_high, 5}, {deess_amount, 0.75f}}, false}},
        {HIPHOP, "Melodic rap", "Half sung, clearly tuned, with a soft echo.", {75, 85, 28, {{echo_on, 1}, {echo_ms, 330}, {echo_repeat, 0.25f}, {echo_mix, 0.14f}, {layers_on, 1}, {doubles, 0.25f}}, true}},
        {HIPHOP, "Emo rap", "Hard tune with grit and a sad, wide room.", {65, 100, 55, {{warmth_amount, 0.8f}, {eq_high, 2}, {echo_on, 1}, {echo_ms, 300}, {echo_repeat, 0.3f}, {echo_mix, 0.15f}}, true}},
        {HIPHOP, "Cloud rap", "Hazy and far away, floating in echo.", {50, 100, 85, {{eq_high, 1}, {echo_on, 1}, {echo_ms, 460}, {echo_repeat, 0.45f}, {echo_mix, 0.25f}, {layers_on, 1}, {doubles, 0.3f}}, true}},
        {HIPHOP, "Rage rap", "Bright hard tune, pushed until it breaks up.", {85, 100, 22, {{eq_high, 5}, {phone_on, 1}, {phone_low, 90}, {phone_high, 11000}, {phone_crunch, 0.4f}, {layers_on, 1}, {doubles, 0.4f}}, true}},
        {HIPHOP, "Drill", "Dark, cold and right in your ear.", {85, 25, 10, {{eq_low, 2}, {eq_high, -1}, {warmth_amount, 0.5f}, {layers_on, 1}, {octave, 0.15f}}, false}},
        {HIPHOP, "West coast", "Laid-back and full, with low doubles.", {75, 0, 12, {{eq_low, 1.5f}, {eq_high, 2}, {layers_on, 1}, {doubles, 0.35f}, {octave, 0.2f}}, false}},
        {HIPHOP, "Crunk", "A shouting crowd of you, loud and rough.", {90, 0, 12, {{warmth_amount, 1}, {layers_on, 1}, {doubles, 0.8f}, {octave, 0.3f}, {echo_on, 1}, {echo_ms, 95}, {echo_repeat, 0.1f}, {echo_mix, 0.2f}}, false}},
        {HIPHOP, "Memphis tape", "Dark, worn-out tape from an old car stereo.", {70, 0, 18, {{shift_on, 1}, {shift_size, -2}, {phone_on, 1}, {phone_low, 130}, {phone_high, 4500}, {phone_crunch, 0.4f}, {layers_on, 1}, {octave, 0.2f}, {wobble_on, 1}, {wobble_ms, 1}, {wobble_hz, 0.6f}}, false}},
        {HIPHOP, "Slowed", "Huge, sleepy and deep, but still on the note.", {60, 20, 40, {{shift_on, 1}, {shift_size, -5}, {eq_high, 0}, {layers_on, 1}, {octave, 0.55f}, {echo_on, 1}, {echo_ms, 480}, {echo_repeat, 0.35f}, {echo_mix, 0.2f}}, false}},
        {HIPHOP, "Ad-libs", "Thin and echoing, for shouts behind the rap.", {70, 60, 35, {{phone_on, 1}, {phone_low, 450}, {phone_high, 7000}, {phone_crunch, 0.15f}, {layers_on, 1}, {doubles, 0.6f}, {echo_on, 1}, {echo_ms, 250}, {echo_repeat, 0.35f}, {echo_mix, 0.3f}}, true}},

        {POP, "Chart pop", "Bright, tight and wide. Clearly tuned.", {80, 75, 22, {{eq_high, 5}, {layers_on, 1}, {doubles, 0.35f}}, true}},
        {POP, "Whisper pop", "Very close and quiet, with soft doubles.", {70, 20, 12, {{comp_amount, 0.9f}, {eq_low, 1}, {eq_high, 4}, {reverb_size, 0.2f}, {layers_on, 1}, {doubles, 0.5f}}, false}},
        {POP, "Stadium pop", "A big chorus with a hall and a long echo.", {70, 45, 60, {{reverb_size, 0.8f}, {echo_on, 1}, {echo_ms, 375}, {echo_repeat, 0.3f}, {echo_mix, 0.15f}, {layers_on, 1}, {doubles, 0.45f}}, false}},
        {POP, "Bubblegum", "Sweet, bright and a little younger.", {75, 70, 20, {{shift_on, 1}, {shift_size, 2}, {eq_high, 5}, {layers_on, 1}, {doubles, 0.4f}}, true}},
        {POP, "Hyperpop", "Tiny, shiny and tuned as hard as it goes.", {85, 100, 18, {{shift_on, 1}, {shift_size, 5}, {eq_high, 5}, {phone_on, 1}, {phone_low, 120}, {phone_high, 12000}, {phone_crunch, 0.25f}, {layers_on, 1}, {doubles, 0.6f}}, true}},
        {POP, "K-pop", "Glossy and exact, with wide doubles.", {85, 80, 26, {{eq_low, -2}, {eq_high, 6}, {deess_amount, 0.75f}, {layers_on, 1}, {doubles, 0.45f}}, true}},
        {POP, "J-pop", "Light, clear and quick, with a bright room.", {75, 70, 30, {{eq_low, -3}, {eq_high, 6}, {warmth_amount, 0.1f}, {reverb_size, 0.45f}, {layers_on, 1}, {doubles, 0.25f}}, true}},
        {POP, "Modern R&B", "Silky tuning, warm lows and a lazy echo.", {65, 80, 42, {{eq_low, 1.5f}, {eq_high, 2}, {echo_on, 1}, {echo_ms, 400}, {echo_repeat, 0.3f}, {echo_mix, 0.15f}, {layers_on, 1}, {doubles, 0.35f}}, true}},
        {POP, "Dark R&B", "High, lonely and wrapped in haze.", {55, 60, 78, {{eq_low, -2}, {eq_high, 2}, {reverb_size, 0.85f}, {echo_on, 1}, {echo_ms, 500}, {echo_repeat, 0.4f}, {echo_mix, 0.2f}}, true}},
        {POP, "Reggaeton", "Punchy and tuned, with a short bounce.", {80, 90, 22, {{warmth_amount, 0.45f}, {echo_on, 1}, {echo_ms, 160}, {echo_repeat, 0.2f}, {echo_mix, 0.18f}, {layers_on, 1}, {doubles, 0.3f}}, true}},
        {POP, "Afrobeats", "Smooth, warm and sunny, with light tuning.", {65, 70, 30, {{eq_low, 1}, {eq_high, 3}, {echo_on, 1}, {echo_ms, 280}, {echo_repeat, 0.25f}, {echo_mix, 0.12f}, {layers_on, 1}, {doubles, 0.25f}}, true}},
        {POP, "Country", "Clear and honest, with a little slapback.", {65, 40, 18, {{eq_high, 3}, {echo_on, 1}, {echo_ms, 120}, {echo_repeat, 0.05f}, {echo_mix, 0.15f}, {layers_on, 1}, {doubles, 0.15f}}, false}},

        {ROCK, "Arena rock", "Big and wide, over the heads of a crowd.", {80, 20, 48, {{warmth_amount, 0.8f}, {reverb_size, 0.75f}, {echo_on, 1}, {echo_ms, 380}, {echo_repeat, 0.25f}, {echo_mix, 0.15f}, {layers_on, 1}, {doubles, 0.5f}}, false}},
        {ROCK, "Blues rock", "Warm tube grit with a quick echo.", {65, 0, 22, {{eq_low, 1}, {eq_high, 0}, {warmth_amount, 1}, {echo_on, 1}, {echo_ms, 130}, {echo_repeat, 0.1f}, {echo_mix, 0.2f}}, false}},
        {ROCK, "Garage rock", "A cheap mic turned up far too loud.", {80, 0, 14, {{phone_on, 1}, {phone_low, 280}, {phone_high, 5000}, {phone_crunch, 0.6f}, {echo_on, 1}, {echo_ms, 105}, {echo_repeat, 0.1f}, {echo_mix, 0.2f}}, false}},
        {ROCK, "Punk", "Raw, dry and in your face.", {90, 0, 6, {{comp_amount, 0.9f}, {eq_low, -3}, {eq_mid, 1}, {warmth_amount, 1}}, false}},
        {ROCK, "Pop punk", "Tight, bright and doubled, in tune.", {85, 65, 14, {{eq_high, 5}, {warmth_amount, 0.6f}, {layers_on, 1}, {doubles, 0.6f}}, true}},
        {ROCK, "Grunge", "Thick, murky and torn at the edges.", {70, 0, 20, {{eq_high, -1}, {phone_on, 1}, {phone_low, 100}, {phone_high, 6500}, {phone_crunch, 0.4f}, {layers_on, 1}, {doubles, 0.4f}}, false}},
        {ROCK, "Shoegaze", "Soft and buried under a wall of reverb.", {45, 25, 100, {{eq_high, 0}, {reverb_mix, 0.55f}, {layers_on, 1}, {doubles, 0.8f}, {wobble_on, 1}, {wobble_ms, 1.5f}, {wobble_hz, 0.5f}}, false}},
        {ROCK, "Psychedelic", "Swirling, with echoes that melt together.", {50, 0, 55, {{wobble_on, 1}, {wobble_ms, 3}, {wobble_hz, 0.7f}, {echo_on, 1}, {echo_ms, 290}, {echo_repeat, 0.5f}, {echo_mix, 0.3f}, {layers_on, 1}, {doubles, 0.5f}}, false}},
        {ROCK, "Goth", "Deep and cold, in an empty crypt.", {60, 0, 75, {{shift_on, 1}, {shift_size, -2}, {eq_low, 2}, {eq_high, 0}, {reverb_size, 0.9f}, {echo_on, 1}, {echo_ms, 420}, {echo_repeat, 0.3f}, {echo_mix, 0.15f}}, false}},
        {ROCK, "Nu metal", "Gritty, with a low double underneath.", {90, 0, 14, {{phone_on, 1}, {phone_low, 90}, {phone_high, 9000}, {phone_crunch, 0.45f}, {layers_on, 1}, {doubles, 0.4f}, {octave, 0.35f}}, false}},
        {ROCK, "Metal scream", "Makes a shout sound like a full scream.", {100, 0, 25, {{comp_amount, 1}, {eq_high, 3}, {phone_on, 1}, {phone_low, 140}, {phone_high, 9000}, {phone_crunch, 0.85f}, {layers_on, 1}, {doubles, 0.6f}, {octave, 0.2f}}, false}},
        {ROCK, "Death growl", "A growl from something three times your size.", {100, 0, 28, {{comp_amount, 1}, {shift_on, 1}, {shift_size, -6}, {phone_on, 1}, {phone_low, 60}, {phone_high, 5500}, {phone_crunch, 0.7f}, {layers_on, 1}, {doubles, 0.4f}, {octave, 0.7f}}, false}},

        {DANCE, "Club autotune", "The sound that jumps from note to note.", {75, 100, 18, {{eq_high, 5}, {layers_on, 1}, {doubles, 0.25f}}, true}},
        {DANCE, "House diva", "Strong and bright, in a big warm hall.", {75, 25, 48, {{eq_high, 4}, {reverb_size, 0.7f}, {echo_on, 1}, {echo_ms, 240}, {echo_repeat, 0.3f}, {echo_mix, 0.15f}, {layers_on, 1}, {doubles, 0.3f}}, false}},
        {DANCE, "Eurodance", "Loud, shiny and tuned, like a nineties club.", {80, 75, 42, {{eq_low, -2}, {eq_high, 6}, {reverb_size, 0.65f}, {echo_on, 1}, {echo_ms, 220}, {echo_repeat, 0.25f}, {echo_mix, 0.15f}, {layers_on, 1}, {doubles, 0.6f}}, true}},
        {DANCE, "Trance", "Weightless, with echoes that never seem to end.", {55, 45, 90, {{eq_low, -3}, {eq_high, 4}, {echo_on, 1}, {echo_ms, 435}, {echo_repeat, 0.55f}, {echo_mix, 0.3f}, {layers_on, 1}, {doubles, 0.3f}}, false}},
        {DANCE, "Future bass", "Small, bright and stacked, with hard tuning.", {75, 100, 50, {{shift_on, 1}, {shift_size, 3}, {eq_high, 5}, {layers_on, 1}, {doubles, 0.8f}}, true}},
        {DANCE, "Vocal chop", "A tiny voice that bounces around the beat.", {80, 100, 35, {{shift_on, 1}, {shift_size, 4}, {eq_low, -5}, {echo_on, 1}, {echo_ms, 125}, {echo_repeat, 0.55f}, {echo_mix, 0.4f}, {layers_on, 1}, {doubles, 0.3f}}, true}},
        {DANCE, "Dubstep", "A big, broken machine voice.", {90, 100, 16, {{shift_on, 1}, {shift_size, -4}, {phone_on, 1}, {phone_low, 80}, {phone_high, 7500}, {phone_crunch, 0.55f}, {layers_on, 1}, {doubles, 0.3f}, {octave, 0.5f}}, true}},
        {DANCE, "Drum and bass", "Airy and clean, with a quick echo.", {65, 40, 48, {{eq_low, -3}, {eq_high, 5}, {echo_on, 1}, {echo_ms, 172}, {echo_repeat, 0.45f}, {echo_mix, 0.25f}}, false}},
        {DANCE, "Techno voice", "Cold and flat, on one low note.", {80, 0, 25, {{robot_on, 1}, {robot_note, 43}, {shift_on, 1}, {shift_size, -2}, {phone_on, 1}, {phone_low, 200}, {phone_high, 5000}, {phone_crunch, 0.3f}, {echo_on, 1}, {echo_ms, 230}, {echo_repeat, 0.45f}, {echo_mix, 0.25f}}, false}},
        {DANCE, "Talk box", "A voice squeezed through a synth.", {85, 100, 12, {{shift_on, 1}, {shift_size, 2}, {phone_on, 1}, {phone_low, 250}, {phone_high, 3800}, {phone_crunch, 0.5f}, {layers_on, 1}, {doubles, 0.5f}}, true}},
        {DANCE, "Synth choir", "Tuned harmonies, like chords. Needs the song's key.", {75, 100, 35, {{eq_high, 4}, {layers_on, 1}, {doubles, 0.4f}, {harm_up, 0.6f}, {harm_down, 0.6f}}, true}},
        {DANCE, "Dub", "Warm, with deep echoes that keep rolling.", {60, 0, 35, {{eq_low, 2}, {eq_high, 0}, {warmth_amount, 0.6f}, {echo_on, 1}, {echo_ms, 560}, {echo_repeat, 0.6f}, {echo_mix, 0.4f}}, false}},

        {RETRO, "Gramophone", "A crackly record from the twenties.", {50, 0, 12, {{phone_on, 1}, {phone_low, 550}, {phone_high, 2700}, {phone_crunch, 0.55f}, {wobble_on, 1}, {wobble_ms, 1.5f}, {wobble_hz, 1.3f}}, false}},
        {RETRO, "Crooner", "Smooth and close, in front of a big band.", {60, 0, 28, {{eq_low, 2.5f}, {eq_high, -2}, {warmth_amount, 0.6f}, {reverb_size, 0.45f}}, false}},
        {RETRO, "Fifties rock", "A hot mic with a snappy slapback.", {65, 0, 16, {{eq_low, -2}, {eq_high, 0}, {warmth_amount, 0.9f}, {phone_on, 1}, {phone_low, 130}, {phone_high, 7000}, {phone_crunch, 0.1f}, {echo_on, 1}, {echo_ms, 125}, {echo_repeat, 0.12f}, {echo_mix, 0.42f}}, false}},
        {RETRO, "Doo-wop", "Street-corner harmonies. Needs the song's key.", {55, 40, 32, {{eq_high, -1}, {warmth_amount, 0.6f}, {reverb_size, 0.4f}, {layers_on, 1}, {harm_up, 0.45f}, {harm_down, 0.5f}, {octave, 0.25f}}, false}},
        {RETRO, "Sixties pop", "Doubled, with a ringing echo chamber.", {60, 0, 50, {{warmth_amount, 0.7f}, {reverb_size, 0.5f}, {phone_on, 1}, {phone_low, 140}, {phone_high, 7500}, {phone_crunch, 0.05f}, {layers_on, 1}, {doubles, 0.7f}}, false}},
        {RETRO, "Sixties soul", "Warm, rough and full of heart.", {75, 0, 30, {{eq_low, 1}, {eq_high, 0}, {warmth_amount, 1}, {reverb_size, 0.35f}}, false}},
        {RETRO, "Soft rock", "Dry, velvet doubles from the seventies.", {60, 25, 12, {{eq_high, 1}, {warmth_amount, 0.5f}, {layers_on, 1}, {doubles, 0.75f}}, false}},
        {RETRO, "Disco", "Bright and breathy, stacked for the dance floor.", {70, 25, 38, {{eq_low, -2}, {eq_high, 5}, {layers_on, 1}, {doubles, 0.65f}, {echo_on, 1}, {echo_ms, 125}, {echo_repeat, 0.1f}, {echo_mix, 0.12f}}, false}},
        {RETRO, "Eighties ballad", "Huge, glossy reverb and a slow echo.", {70, 20, 78, {{eq_high, 5}, {reverb_size, 0.85f}, {echo_on, 1}, {echo_ms, 430}, {echo_repeat, 0.3f}, {echo_mix, 0.18f}, {layers_on, 1}, {doubles, 0.4f}}, false}},
        {RETRO, "Synthwave", "Neon lights, a soft wobble and a long hall.", {65, 50, 62, {{eq_high, 3}, {wobble_on, 1}, {wobble_ms, 1.5f}, {wobble_hz, 0.8f}, {echo_on, 1}, {echo_ms, 350}, {echo_repeat, 0.35f}, {echo_mix, 0.2f}, {layers_on, 1}, {doubles, 0.6f}}, false}},
        {RETRO, "New wave", "Cool and distant, with a sharp little echo.", {70, 0, 32, {{eq_low, -4}, {eq_high, 4}, {warmth_on, 0}, {echo_on, 1}, {echo_ms, 140}, {echo_repeat, 0.25f}, {echo_mix, 0.25f}, {layers_on, 1}, {doubles, 0.4f}}, false}},
        {RETRO, "Cassette", "A worn home tape that wobbles a bit.", {50, 0, 14, {{warmth_amount, 0.7f}, {phone_on, 1}, {phone_low, 90}, {phone_high, 5500}, {phone_crunch, 0.2f}, {wobble_on, 1}, {wobble_ms, 2}, {wobble_hz, 0.9f}}, false}},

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
