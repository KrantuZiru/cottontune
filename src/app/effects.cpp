#include "app/effects.h"
#include <cmath>
#include "app/pitch_view.h"

namespace {
std::string whole(float v, const char* unit) { return std::to_string(int(std::lround(v))) + unit; }
std::string ms(float v) { return whole(v, " ms"); }
std::string hz(float v) { return whole(v, " Hz"); }
std::string db(float v) {
    const int tenths = int(std::lround(v * 10));
    return std::string(tenths > 0 ? "+" : tenths < 0 ? "-" : "") + std::to_string(std::abs(tenths) / 10) + "." + std::to_string(std::abs(tenths) % 10) + " dB";
}
std::string keys(float v) { const int n = int(std::lround(v)); return (n > 0 ? "+" : "") + std::to_string(n); }
std::string tenth(float v, const char* unit) { const int t = int(std::lround(v * 10)); return std::to_string(t / 10) + "." + std::to_string(t % 10) + unit; }
std::string tenth_ms(float v) { return tenth(v, " ms"); }
std::string tenth_hz(float v) { return tenth(v, " Hz"); }
std::string percent(float v) { return whole(v * 100, "%"); }
}

const std::vector<EffectGroup>& effect_groups() {
    static const std::vector<EffectGroup> all = {
        {"Low-cut and noise gate", Panel::clean,
         {{P::lowcut_on, "Low-cut", "Removes rumble and desk bumps below your voice.", {{P::lowcut_hz, "Below", 5, hz}}},
          {P::gate_on, "Noise gate", "Turns the background down when you aren't singing. Raise it if others hear your room.", {{P::gate_db, "Closes at", 1, db}}}}},
        {"Autotune", Panel::effects, {{P::tune_on, "Autotune", "Moves your voice to the right notes. 0 ms sounds robotic, 150 ms or more sounds natural.",
                       {{P::tune_ms, "Speed", 5, ms}, {P::tune_amount, "Amount", 0.01f, percent}}}}},
        {"EQ", Panel::clean, {{P::eq_on, "EQ", "Makes the low, middle or high part of your voice louder or quieter.",
                 {{P::eq_low, "Low", 0.5f, db}, {P::eq_mid, "Middle", 0.5f, db}, {P::eq_high, "High", 0.5f, db}}}}},
        {"Compressor", Panel::clean, {{P::comp_on, "Compressor", "Evens out loud and quiet notes.", {{P::comp_amount, "Amount", 0.01f, percent}}}}},
        {"De-esser", Panel::clean, {{P::deess_on, "De-esser", "Softens sharp \"s\" sounds.", {{P::deess_amount, "Amount", 0.01f, percent}}}}},
        {"Warmth", Panel::clean, {{P::warmth_on, "Warmth", "Adds a little richness, like an old studio mic.", {{P::warmth_amount, "Amount", 0.01f, percent}}}}},
        {"Layers", Panel::effects, {{P::layers_on, "Layers", "Adds copies of your voice. The two harmonies need your key.",
                     {{P::doubles, "Doubles", 0.01f, percent}, {P::octave, "Octave below", 0.01f, percent},
                      {P::harm_up, "Harmony above", 0.01f, percent}, {P::harm_down, "Harmony below", 0.01f, percent}}}}},
        {"Echo", Panel::effects, {{P::echo_on, "Echo", "Repeats what you sing.",
                   {{P::echo_ms, "Time", 5, ms}, {P::echo_repeat, "Repeats", 0.01f, percent}, {P::echo_mix, "Amount", 0.01f, percent}}}}},
        {"Reverb", Panel::effects, {{P::reverb_on, "Reverb", "Puts your voice in a room or hall.",
                     {{P::reverb_size, "Size", 0.01f, percent}, {P::reverb_mix, "Amount", 0.01f, percent}}}}},
        {"Deeper / higher", Panel::special, {{P::shift_on, "Deeper / higher", "Makes your own voice deeper or higher, and the person bigger or smaller. A new voice only gets the pitch.",
                              {{P::shift_keys, "Pitch", 1, keys}, {P::shift_size, "Smaller", 1, keys}}}}},
        {"Robot", Panel::special, {{P::robot_on, "Robot", "Holds one note, whatever you sing.", {{P::robot_note, "Note", 1, [](float v) { return note_name(int(std::lround(v))); }}}}}},
        {"Phone line", Panel::special, {{P::phone_on, "Phone line", "Leaves only the middle of the sound, as a phone or an old radio does.",
                         {{P::phone_low, "From", 10, hz}, {P::phone_high, "To", 50, hz}, {P::phone_crunch, "Crunch", 0.01f, percent}}}}},
        {"Wobble", Panel::special, {{P::wobble_on, "Wobble", "Moves the pitch up and down, as if through water.",
                     {{P::wobble_ms, "Depth", 0.5f, tenth_ms}, {P::wobble_hz, "Speed", 0.1f, tenth_hz}}}}},
        {"Output gate", Panel::clean, {{P::out_gate_on, "Output gate", "Sends full silence when you stop, after echo and reverb have faded. Raise it if others still hear noise.",
                          {{P::out_gate_db, "Closes at", 1, db}}}}},
        {"Limiter", Panel::clean, {{std::nullopt, "Limiter", "", {}}}},
    };
    return all;
}
