#include "app/store.h"
#include "check.h"
#include "temp.h"
#include "model_rig.h"
#include <fstream>
#include <windows.h>

static void write(const std::filesystem::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }

TEST(settings_defaults) {
    Temp t;
    const Settings s = load(t.dir);
    CHECK(s == Settings{});
    CHECK(s.sound == "Polished");
    CHECK(!s.low_delay && !s.on);
}

TEST(settings_round_trip) {
    Temp t;
    Settings s;
    s.mics = {{"{0.0.1}.{a=b}", "Mic [1] = best; #2", -3.5f}, {"id2", "\xE3\x83\x9E\xE3\x82\xA4\xE3\x82\xAF", 4}};
    s.cable = "c"; s.monitor = "m"; s.monitor_gain_db = -12.25f;
    s.low_delay = s.on = s.bypass = s.old_look = s.segoe = s.headphone_note_seen = s.guide_done = true;
    s.panel = Panel::special;
    s.sound = "My [x] = y"; s.polish = 10; s.tune = 0; s.space = 100;
    s.edits = {{P::eq_low, -2.5f}, {P::echo_on, 1}};
    s.mine["My [x] = y"] = {12, 34, 56, {{P::doubles, 0.25f}}, true};
    s.mine["\xE6\xAD\x8C \\n"] = {1, 2, 3, {}, false};
    s.key_root = 9; s.key_minor = 1;
    s.voices = {{"D:\\Voices\\a|b=c.pth", "a|b=c", -7}, {"\xE6\xAD\x8C.pth", "\xE6\xAD\x8C", 24}};
    s.placed = s.on_top = s.shortcuts = true; s.x = -1200; s.y = 40;
    s.zoom = 1.25f; s.width = 1400;
    s.voice = "\xE6\xAD\x8C.pth"; s.voice_speed = 2;
    CHECK(save(t.dir, s));
    CHECK(load(t.dir) == s);
}

TEST(settings_folder_is_created) {
    Temp t;
    CHECK(save(t.dir / "a" / "b", Settings{}));
    CHECK(std::filesystem::exists(t.dir / "a" / "b" / "settings.ini"));
}

TEST(damaged_file_is_backed_up) {
    for (const std::string& bad : {std::string("\x00\x01\xff garbage", 11), std::string(""), std::string("[mic]\nid=x\n")}) {
        Temp t;
        write(t.dir / "settings.ini", bad);
        Settings want;
        want.guide_done = true;                  // not new here, so no guide
        CHECK(load(t.dir) == want);
        CHECK(std::filesystem::exists(t.dir / "settings.bad.ini"));
    }
}

TEST(older_file_gets_missing_keys) {
    Temp t;
    write(t.dir / "settings.ini", "Krantu Voice settings\ncable=abc\nfrom_the_future=1\n");
    Settings want;
    want.cable = "abc";
    want.guide_done = true;
    CHECK(load(t.dir) == want);
}

TEST(silly_values_are_ignored) {
    Temp t;
    write(t.dir / "settings.ini", "Krantu Voice settings\r\nkey_root=99\r\ntune=5000\r\nmonitor_gain_db=nan\r\non=maybe\r\nedit.eq_low=900\r\nedit.nope=1\r\nlow_delay=1\r\n");
    const Settings s = load(t.dir);
    CHECK(s.key_root == -1);
    CHECK(s.tune == -1);
    CHECK_NEAR(s.monitor_gain_db, -6, 0);
    CHECK(!s.on);
    CHECK(s.low_delay);
    CHECK(s.edits.size() == 1 && s.edits.at(P::eq_low) == 12);
}

TEST(unknown_sound_becomes_polished) {
    Temp t;
    write(t.dir / "settings.ini", "Krantu Voice settings\nsound=Deleted one\n");
    CHECK(load(t.dir).sound == "Polished");
}

TEST(damage_after_the_first_line_is_backed_up) {
    for (const std::string bad : {"tune=5#00", "sou", "mine=Stage|60|3", "edit.eq_low=x"}) {
        Temp t;
        write(t.dir / "settings.ini", "Krantu Voice settings\ncable=abc\n" + bad + "\n");
        CHECK(load(t.dir).cable == "abc");
        CHECK(std::filesystem::exists(t.dir / "settings.bad.ini"));
    }
    Temp good;
    save(good.dir, Settings{});
    load(good.dir);
    CHECK(!std::filesystem::exists(good.dir / "settings.bad.ini"));
}
TEST(only_effects_can_be_edited_in_the_file) {
    Temp t;
    write(t.dir / "settings.ini", "Krantu Voice settings\nedit.monitor_on=1\nedit.input_gain_db=24\nedit.gate_on=0\n");
    CHECK((load(t.dir).edits == Values{{P::gate_on, 0}}));
}
TEST(locked_settings_are_not_lost) {
    AppRig r;
    r.app->save_sound("Stage");
    r.app.reset();
    const auto file = r.temp.dir / "settings.ini";
    const HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(h != INVALID_HANDLE_VALUE);
    r.relaunch();
    CHECK(r.says("could not be read"));
    r.app->set_polish(10);
    r.app->flush();
    CloseHandle(h);
    CHECK(load(r.temp.dir).mine.contains("Stage"));         // still there: nothing was saved over it
    r.app->flush();                                         // the change was not forgotten either
    CHECK(load(r.temp.dir).polish == 10);
    std::filesystem::rename(r.temp.dir / "settings.bad.ini", file);
    CHECK(load(r.temp.dir).mine.contains("Stage"));
}
TEST(silly_voice_lines_are_ignored) {
    Temp t;
    write(t.dir / "settings.ini", "Krantu Voice settings\nvoice_file=99|a.pth|a\nvoice_file=3||b\nvoice_file=5|c.pth|c\nvoice_speed=3\nedit.voice_pitch=12\nedit.voice_speed=2\n");
    const Settings s = load(t.dir);
    CHECK(s.voices.size() == 1 && s.voices[0].name == "c" && s.voices[0].pitch == 5);
    CHECK(s.voice_speed == 0 && s.voice.empty());
    CHECK(s.edits.empty());
}
TEST(a_chosen_voice_missing_from_the_list_stays_chosen) {       // or the real voice would go out
    Temp t;
    write(t.dir / "settings.ini", "Krantu Voice settings\nvoice_file=x|D:\\\\Singer.pth|Singer\nvoice=D:\\\\Singer.pth\n");
    const Settings s = load(t.dir);
    CHECK(s.voice == "D:\\Singer.pth");
    CHECK(s.voices.size() == 1 && s.voices[0].name == "Singer" && s.voices[0].pitch == 0);
}

TEST(a_saved_sound_named_like_a_new_preset_is_kept) {
    Temp t;
    write(t.dir / "settings.ini", "Krantu Voice settings\nsound=Robot\nmine=Robot|11|22|33|0|echo_on=1\nmine=Pop|1|2|3|0\nmine=Pop (mine)|4|5|6|0\n");
    const Settings s = load(t.dir);
    CHECK(s.sound == "Robot (mine)" && s.mine.at("Robot (mine)").tune == 22 && s.mine.at("Robot (mine)").extra.at(P::echo_on) == 1);
    CHECK(s.mine.size() == 3 && s.mine.at("Pop (mine)").polish == 4 && s.mine.at("Pop (mine) (mine)").polish == 1);
}

TEST(settings_from_before_the_tabs_are_not_damaged) {
    Temp t;
    write(t.dir / "settings.ini", "Krantu Voice settings\nmore_open=1\npitch_open=0\ncolumns=2\ncable=abc\n");
    const Settings s = load(t.dir);
    CHECK(s.cable == "abc" && s.panel == Panel::sounds && s.guide_done);
    CHECK(!std::filesystem::exists(t.dir / "settings.bad.ini"));
}

TEST(everyone_gets_the_grey_and_orange_back) {               // the old name of this box didn't say what it did
    Temp t;
    write(t.dir / "settings.ini", "Cottontune settings\nold_look=1\ncable=abc\n");
    Settings s = load(t.dir);
    CHECK(!s.old_look && s.cable == "abc" && !std::filesystem::exists(t.dir / "settings.bad.ini"));
    s.old_look = true;                                       // chosen again, it stays
    save(t.dir, s);
    CHECK(load(t.dir).old_look);
}
TEST(settings_with_an_older_first_line_still_load) {
    for (const char* first : {"Cottontone settings", "Krantu Voice settings"}) {
        Temp t;
        write(t.dir / "settings.ini", std::string(first) + "\ncable=abc\n");
        CHECK(load(t.dir).cable == "abc" && !std::filesystem::exists(t.dir / "settings.bad.ini"));
    }
}
TEST(settings_come_along_from_the_old_name) {
    Temp was, is;
    const auto folder = is.dir / "Cottontune";
    bring_along(was.dir / "nothing", folder);                // never used before
    CHECK(!std::filesystem::exists(folder) && !load(folder).guide_done);
    write(was.dir / "settings.ini", "Krantu Voice settings\ncable=abc\nmine=Loud|1|2|3|0\nsound=Loud\nvoice_file=5|c.pth|c\n");
    bring_along(was.dir, folder);
    Settings s = load(folder);
    CHECK(s.cable == "abc" && s.sound == "Loud" && s.mine.size() == 1 && s.voices.size() == 1 && s.guide_done);
    CHECK(std::filesystem::exists(was.dir / "settings.ini"));                 // the old app still has its own
    s.cable = "new";
    CHECK(save(folder, s));
    bring_along(was.dir, folder);                                             // only once
    CHECK(load(folder).cable == "new");
}
