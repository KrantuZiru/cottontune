#include "app/sounds.h"
#include <cctype>
#include <set>
#include "check.h"
#include "signals.h"

namespace {
float value(const Values& v, P p) { const auto i = v.find(p); return i == v.end() ? -999 : i->second; }
Resolved use(const char* name, int root = -1, const Values& edits = {}) {
    Settings s;
    choose_sound(s, name);
    return resolve(chosen(s), edits, root, 0);
}
}

TEST(table_values) {
    CHECK(built_in().size() == 100);
    CHECK(built_in()[1].name == "Polished" && is_built_in("Dreamy") && !is_built_in("Mine"));
    const Values v = use("Polished").values;
    CHECK_NEAR(value(v, P::comp_amount), 0.48, 1e-4);
    CHECK_NEAR(value(v, P::eq_low), -1.2, 1e-4);
    CHECK_NEAR(value(v, P::eq_mid), -2.4, 1e-4);
    CHECK_NEAR(value(v, P::eq_high), 2.4, 1e-4);
    CHECK_NEAR(value(v, P::deess_amount), 0.42, 1e-4);
    CHECK_NEAR(value(v, P::warmth_amount), 0.21, 1e-4);
    CHECK_NEAR(value(v, P::tune_amount), 0.82, 1e-4);
    CHECK_NEAR(value(v, P::tune_ms), 105.625, 1e-2);
    CHECK_NEAR(value(v, P::reverb_mix), 0.1125, 1e-4);
    CHECK_NEAR(value(v, P::reverb_size), 0.45, 1e-4);
    CHECK_NEAR(value(v, P::echo_mix), 0.0625, 1e-4);
    CHECK(value(v, P::echo_on) == 0 && value(v, P::layers_on) == 0 && value(v, P::tune_on) == 1);
    CHECK(value(use("Natural").values, P::tune_on) == 0);
    const Values d = use("Dreamy").values;
    CHECK(value(d, P::echo_on) == 1 && value(d, P::echo_ms) == 380 && value(d, P::layers_on) == 1);
    CHECK_NEAR(value(d, P::doubles), 0.35, 1e-4);
    for (auto& b : built_in()) {
        const Values all = use(b.name.c_str()).values;
        for (int i = int(P::lowcut_on); i < int(P::count); ++i)
            CHECK(all.contains(P(i)) == (P(i) < P::voice_pitch));     // the voice is no part of a sound
    }
}
TEST(unknown_key_caps_tune_at_50) {
    Sound s;
    s.tune = 90;
    const Resolved r = resolve(s, {}, -1, 0);
    CHECK(value(r.values, P::tune_ms) == value(tune(50), P::tune_ms));
    CHECK(r.note.find("key") != std::string::npos);
    const Resolved known = resolve(s, {}, 0, 0);
    CHECK(value(known.values, P::tune_ms) == value(tune(90), P::tune_ms) && known.note.empty());
}
TEST(hard_tune_not_capped) {
    const Resolved r = use("Hard tune");
    CHECK(value(r.values, P::tune_ms) == 0 && value(r.values, P::tune_amount) == 1 && r.note.empty());
}
TEST(big_chorus_without_key_uses_octave) {
    const Resolved r = use("Big chorus");
    CHECK(value(r.values, P::harm_up) == 0 && value(r.values, P::harm_down) == 0);
    CHECK_NEAR(value(r.values, P::octave), 0.35, 1e-4);
    CHECK(r.note.find("key") != std::string::npos);
    const Resolved k = use("Big chorus", 7);
    CHECK_NEAR(value(k.values, P::harm_up), 0.4, 1e-4);
    CHECK(value(k.values, P::octave) == 0 && k.note.empty() && value(k.values, P::key_root) == 7);
}
TEST(edits_win_over_the_sound) {
    CHECK(value(use("Polished", -1, {{P::reverb_mix, 0.9f}, {P::gate_on, 0}}).values, P::reverb_mix) == 0.9f);
    CHECK(value(use("Polished", -1, {{P::gate_on, 0}}).values, P::gate_on) == 0);
}
TEST(slider_clears_its_group_edits_only) {
    Settings s;
    s.edits = {{P::comp_amount, 1}, {P::eq_low, 5}, {P::reverb_mix, 1}, {P::echo_ms, 500}};
    move_slider(s, &Settings::polish, 20);
    CHECK((s.edits == Values{{P::reverb_mix, 1}, {P::echo_ms, 500}}));
    CHECK(s.polish == 20 && chosen(s).polish == 20 && chosen(s).tune == 35);
    move_slider(s, &Settings::space, 300);
    CHECK(s.space == 100 && (s.edits == Values{{P::echo_ms, 500}}));
}
TEST(slider_moves_a_saved_sound_too) {
    Settings s;                                     // the saved sound has its own compressor setting
    CHECK(save_mine(s, "Loud", chosen(s), {{P::comp_amount, 1}, {P::echo_on, 1}}).has_value());
    choose_sound(s, "Loud");
    CHECK(value(resolve(chosen(s), s.edits, -1, 0).values, P::comp_amount) == 1);
    move_slider(s, &Settings::polish, 50);
    CHECK_NEAR(value(resolve(chosen(s), s.edits, -1, 0).values, P::comp_amount), 0.4, 1e-4);
    CHECK(value(resolve(chosen(s), s.edits, -1, 0).values, P::echo_on) == 1);
}
TEST(edited_until_put_back) {
    Settings s;
    CHECK(!edited(s));
    move_slider(s, &Settings::polish, 61);
    CHECK(edited(s));
    move_slider(s, &Settings::polish, 60);
    CHECK(!edited(s));
    s.edits[P::gate_on] = 0;
    CHECK(edited(s));
    choose_sound(s, "Dreamy");
    CHECK(!edited(s) && s.edits.empty() && s.sound == "Dreamy");
}
TEST(save_rename_and_delete) {
    Settings s;
    move_slider(s, &Settings::tune, 12);
    CHECK(save_mine(s, "  My voice ", chosen(s), {{P::echo_on, 1}}) == "My voice");
    CHECK(s.mine.at("My voice").tune == 12 && s.mine.at("My voice").extra.at(P::echo_on) == 1);
    choose_sound(s, "My voice");
    CHECK(rename_mine(s, "My voice", "Stage") == "Stage");
    CHECK(s.sound == "Stage" && s.mine.size() == 1);
    save_mine(s, "Other", Sound{}, {});
    CHECK(!rename_mine(s, "Stage", "Other"));
    CHECK(!rename_mine(s, "Stage", "Dreamy") && !rename_mine(s, "Stage", " "));
    delete_mine(s, "Stage");
    CHECK(s.sound == "Polished" && s.mine.size() == 1);
}
TEST(built_in_cannot_be_overwritten) {
    Settings s;
    CHECK(!save_mine(s, "Polished", Sound{}, {}) && !save_mine(s, " hard TUNE ", Sound{}, {}) && s.mine.empty());
}
TEST(blank_name_refused) {
    Settings s;
    CHECK(!save_mine(s, "", Sound{}, {}) && !save_mine(s, " \t ", Sound{}, {}) && s.mine.empty());
}
namespace {
void switching_has_no_click(int part) {                      // a quarter of the sounds each, so they run at the same time
    Params p;
    Chain c(p);
    const Vec in = sine(261.6f, 5.2f, -20);
    Vec all;
    for (int k = 0; k < 26; ++k) {
        for (auto& [id, v] : use(built_in()[size_t((part * 25 + k) * 13 % 100)].name.c_str(), k % 3 ? 0 : -1).values) p.set(id, v);
        const Vec m = left(render(c, Vec(in.begin() + k * 9600, in.begin() + (k + 1) * 9600)).main);
        all.insert(all.end(), m.begin(), m.end());
    }
    const auto step = [&](int from, int to) { return max_step(Vec(all.begin() + from, all.begin() + to)); };
    for (int at = 9600; at < int(all.size()); at += 9600)    // hardly steeper than the sounds before and after it, which may be rough
        CHECK_OP(step(at, at + 4800), <=, 1.8f * std::max(step(at - 4800, at), step(at + 4800, at + 9500)));
    CHECK_OP(peak(all), >=, 0.05);
}
}
TEST(switching_sounds_has_no_click_1) { switching_has_no_click(0); }
TEST(switching_sounds_has_no_click_2) { switching_has_no_click(1); }
TEST(switching_sounds_has_no_click_3) { switching_has_no_click(2); }
TEST(switching_sounds_has_no_click_4) { switching_has_no_click(3); }

TEST(presets_come_in_groups_with_a_description) {
    const std::vector<std::pair<std::string, int>> want = {{"Sing", 9}, {"Hip-hop", 12}, {"Pop hits", 12}, {"Rock & metal", 12}, {"Dance", 12}, {"Retro", 12}, {"Autotune", 6}, {"Space", 7}, {"Layers", 6}, {"Fun", 8}, {"Talk", 4}};
    std::vector<std::pair<std::string, int>> got;
    std::set<std::string> names;
    for (auto& b : built_in()) {
        if (got.empty() || got.back().first != b.group) got.push_back({b.group, 0});
        ++got.back().second;
        std::string n = b.name;
        for (char& c : n) c = char(std::tolower(c));
        CHECK(names.insert(n).second);
        CHECK(b.name.size() <= 16 && std::string(b.about).size() <= 62 && std::string(b.about).ends_with("."));
    }
    CHECK(got == want);
}
TEST(the_first_five_sound_as_before) {
    CHECK((built_in("Natural")->sound == Sound{35, 0, 10, {}, false}));
    CHECK((built_in("Polished")->sound == Sound{60, 35, 25, {}, false}));
    CHECK((built_in("Dreamy")->sound == Sound{50, 30, 75, {{P::echo_on, 1}, {P::echo_ms, 380}, {P::echo_repeat, 0.35f}, {P::layers_on, 1}, {P::doubles, 0.35f}}, false}));
    CHECK((built_in("Hard tune")->sound == Sound{65, 100, 30, {{P::echo_on, 1}, {P::echo_ms, 120}, {P::echo_repeat, 0.15f}}, true}));
    CHECK((built_in("Big chorus")->sound == Sound{60, 40, 45, {{P::layers_on, 1}, {P::doubles, 0.5f}, {P::harm_up, 0.4f}, {P::harm_down, 0.35f}}, false}));
}
TEST(a_preset_says_when_it_needs_the_key) {
    for (auto& b : built_in()) {
        const bool needs = use(b.name.c_str()).note.find("key") != std::string::npos;
        CHECK(needs == (std::string(b.about).find("Needs the song's key") != std::string::npos));
        CHECK(use(b.name.c_str(), 7).note.empty());
    }
}
TEST(style_presets_stay_in_the_song) {                       // whatever they do, the note is still the one you sing
    const std::set<std::string> styles = {"Hip-hop", "Pop hits", "Rock & metal", "Dance", "Retro"};
    std::set<std::string> same;
    for (auto& b : built_in()) {
        const Values v = use(b.name.c_str(), 0).values;
        std::string sound;
        for (auto& [p, x] : v) sound += std::to_string(x) + " ";
        CHECK(same.insert(sound).second);                    // and no two are alike
        if (!styles.contains(b.group)) continue;
        CHECK(value(v, P::shift_keys) == 0);
        CHECK((value(v, P::robot_on) == 1) == (b.name == "Techno voice"));
        for (auto& [p, x] : b.sound.extra) CHECK(x >= info(p).min && x <= info(p).max);
    }
}
TEST(talk_presets_never_tune) {
    for (auto& b : built_in()) if (std::string(b.group) == "Talk") CHECK(value(use(b.name.c_str()).values, P::tune_on) == 0);
}
namespace {
float loudness_then_silence(const Preset& b) {
    Params p;
    for (auto& [k, v] : use(b.name.c_str(), 0).values) p.set(k, v);
    Vec in;
    for (float hz : {131.0f, 165.0f, 196.0f, 262.0f, 330.0f}) { const Vec note = voice(hz, 0.5f, -16); in.insert(in.end(), note.begin(), note.end()); }
    const size_t sung = in.size();
    in.resize(sung + size_t(SR * 9));
    const Vec out = left(render(p, in).main);
    CHECK(all_finite(out));
    if (peak(Vec(out.end() - 4800, out.end())) != 0) fail_check(__FILE__, __LINE__, b.name + " never goes silent");
    return level_db(Vec(out.begin() + 9600, out.begin() + long(sung)));
}
void about_as_loud(const std::string& group, int part = -1) {           // small tests, so they run at the same time
    const float usual = loudness_then_silence(*built_in("Natural"));
    int n = 0;
    for (auto& b : built_in()) if (b.group == group && (part < 0 || n++ / 4 == part))
        if (const float d = loudness_then_silence(b) - usual; std::abs(d) > 6) fail_check(__FILE__, __LINE__, b.name + " is " + std::to_string(d) + " dB off");
}
}
TEST(hip_hop_presets_are_about_as_loud_and_end_in_silence_1) { about_as_loud("Hip-hop", 0); }
TEST(hip_hop_presets_are_about_as_loud_and_end_in_silence_2) { about_as_loud("Hip-hop", 1); }
TEST(hip_hop_presets_are_about_as_loud_and_end_in_silence_3) { about_as_loud("Hip-hop", 2); }
TEST(pop_presets_are_about_as_loud_and_end_in_silence_1) { about_as_loud("Pop hits", 0); }
TEST(pop_presets_are_about_as_loud_and_end_in_silence_2) { about_as_loud("Pop hits", 1); }
TEST(pop_presets_are_about_as_loud_and_end_in_silence_3) { about_as_loud("Pop hits", 2); }
TEST(rock_presets_are_about_as_loud_and_end_in_silence_1) { about_as_loud("Rock & metal", 0); }
TEST(rock_presets_are_about_as_loud_and_end_in_silence_2) { about_as_loud("Rock & metal", 1); }
TEST(rock_presets_are_about_as_loud_and_end_in_silence_3) { about_as_loud("Rock & metal", 2); }
TEST(dance_presets_are_about_as_loud_and_end_in_silence_1) { about_as_loud("Dance", 0); }
TEST(dance_presets_are_about_as_loud_and_end_in_silence_2) { about_as_loud("Dance", 1); }
TEST(dance_presets_are_about_as_loud_and_end_in_silence_3) { about_as_loud("Dance", 2); }
TEST(retro_presets_are_about_as_loud_and_end_in_silence_1) { about_as_loud("Retro", 0); }
TEST(retro_presets_are_about_as_loud_and_end_in_silence_2) { about_as_loud("Retro", 1); }
TEST(retro_presets_are_about_as_loud_and_end_in_silence_3) { about_as_loud("Retro", 2); }
TEST(sing_presets_are_about_as_loud_and_end_in_silence) { about_as_loud("Sing"); }
TEST(autotune_presets_are_about_as_loud_and_end_in_silence) { about_as_loud("Autotune"); }
TEST(space_presets_are_about_as_loud_and_end_in_silence) { about_as_loud("Space"); }
TEST(layers_presets_are_about_as_loud_and_end_in_silence) { about_as_loud("Layers"); }
TEST(fun_presets_are_about_as_loud_and_end_in_silence) { about_as_loud("Fun"); }
TEST(talk_presets_are_about_as_loud_and_end_in_silence) { about_as_loud("Talk"); }
