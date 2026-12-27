// Every setting the sound engine understands. Safe to set from any thread.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <optional>
#include <string_view>

enum class P {
    bypass, mute, monitor_on, monitor_low_delay,
    input_gain_db, monitor_gain_db,
    lowcut_on, gate_on, tune_on, eq_on, comp_on, deess_on, warmth_on, layers_on, echo_on, reverb_on, out_gate_on,
    lowcut_hz, gate_db,
    tune_ms, tune_amount, key_root, key_minor,
    eq_low, eq_mid, eq_high,
    comp_amount, deess_amount, warmth_amount,
    doubles, harm_up, harm_down, octave,
    echo_ms, echo_repeat, echo_mix,
    reverb_size, reverb_mix,
    out_gate_db,
    shift_on, shift_keys, shift_size,     // your own voice deeper or higher, and smaller or bigger: both in keys
    robot_on, robot_note,                 // holds this note (MIDI)
    phone_on, phone_low, phone_high, phone_crunch,
    wobble_on, wobble_ms, wobble_hz,
    voice_pitch, voice_speed,         // semitones; 0 Quick (80 ms), 1 Balanced, 2 Steady
    voice_range, voice_low, voice_high,   // instead of voice_pitch, keep the new voice between two notes (MIDI)
    voice_smooth,                     // the model hears 60 ms more than it is asked for, so words start and end better
    voice_only,                       // a new voice is made of singing and speech only, not of clicks and bumps
    count
};

struct ParamInfo { const char* name; float min, max, def; };

inline constexpr ParamInfo PARAMS[] = {
    {"bypass", 0, 1, 0}, {"mute", 0, 1, 0}, {"monitor_on", 0, 1, 0}, {"monitor_low_delay", 0, 1, 0},
    {"input_gain_db", -24, 24, 0}, {"monitor_gain_db", -40, 6, -6},
    {"lowcut_on", 0, 1, 0}, {"gate_on", 0, 1, 0}, {"tune_on", 0, 1, 0}, {"eq_on", 0, 1, 0}, {"comp_on", 0, 1, 0},
    {"deess_on", 0, 1, 0}, {"warmth_on", 0, 1, 0}, {"layers_on", 0, 1, 0}, {"echo_on", 0, 1, 0}, {"reverb_on", 0, 1, 0},
    {"out_gate_on", 0, 1, 0},
    {"lowcut_hz", 40, 200, 90}, {"gate_db", -70, -20, -50},
    {"tune_ms", 0, 400, 120}, {"tune_amount", 0, 1, 0.8f}, {"key_root", -1, 11, -1}, {"key_minor", 0, 1, 0},
    {"eq_low", -12, 12, 0}, {"eq_mid", -12, 12, 0}, {"eq_high", -12, 12, 0},
    {"comp_amount", 0, 1, 0}, {"deess_amount", 0, 1, 0}, {"warmth_amount", 0, 1, 0},
    {"doubles", 0, 1, 0}, {"harm_up", 0, 1, 0}, {"harm_down", 0, 1, 0}, {"octave", 0, 1, 0},
    {"echo_ms", 50, 800, 300}, {"echo_repeat", 0, 0.8f, 0.3f}, {"echo_mix", 0, 1, 0},
    {"reverb_size", 0, 1, 0.5f}, {"reverb_mix", 0, 1, 0},
    {"out_gate_db", -70, -20, -40},
    {"shift_on", 0, 1, 0}, {"shift_keys", -12, 12, 0}, {"shift_size", -12, 12, 0},
    {"robot_on", 0, 1, 0}, {"robot_note", 36, 72, 48},
    {"phone_on", 0, 1, 0}, {"phone_low", 20, 1000, 350}, {"phone_high", 300, 12000, 3200}, {"phone_crunch", 0, 1, 0.3f},
    {"wobble_on", 0, 1, 0}, {"wobble_ms", 0, 10, 4}, {"wobble_hz", 0.1f, 8, 1.5f},
    {"voice_pitch", -24, 24, 0}, {"voice_speed", 0, 2, 0}, {"voice_range", 0, 1, 0}, {"voice_low", 36, 84, 52}, {"voice_high", 36, 84, 67}, {"voice_smooth", 0, 1, 0}, {"voice_only", 0, 1, 0},
};
static_assert(std::size(PARAMS) == size_t(P::count));

inline const ParamInfo& info(P p) { return PARAMS[size_t(p)]; }

inline std::optional<P> param(std::string_view name) {
    for (size_t i = 0; i < size_t(P::count); ++i)
        if (name == PARAMS[i].name) return P(i);
    return std::nullopt;
}

class Params {
public:
    Params() { for (size_t i = 0; i < size_t(P::count); ++i) v_[i].store(PARAMS[i].def, std::memory_order_relaxed); }
    void set(P p, float x) {
        if (std::isnan(x)) return;
        v_[size_t(p)].store(std::clamp(x, info(p).min, info(p).max), std::memory_order_relaxed);
    }
    float get(P p) const { return v_[size_t(p)].load(std::memory_order_relaxed); }
    bool on(P p) const { return get(p) > 0.5f; }
private:
    std::array<std::atomic<float>, size_t(P::count)> v_;
};
