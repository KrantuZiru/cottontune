#include "app/store.h"
#include <windows.h>
#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <thread>
#include "app/sounds.h"

namespace {
const std::string FIRST_LINE = "Cottontune settings";
const char* const OLD_FIRST_LINES[] = {"Cottontone settings", "Krantu Voice settings"};

std::string number(float x) {
    char b[32];
    return std::string(b, std::to_chars(b, b + sizeof b, x).ptr);
}
template <class T> bool parse(std::string_view s, T& out, T lo, T hi) {
    T v{};
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size() || !(v >= lo && v <= hi)) return false;
    out = v;
    return true;
}
bool parse(std::string_view s, bool& out) {
    if (s != "0" && s != "1") return false;
    out = s == "1";
    return true;
}
// '|' separates parts, so it and line breaks are escaped inside them.
std::string escape(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (c == '\\') r += "\\\\";
        else if (c == '|') r += "\\p";
        else if (c == '\n') r += "\\n";
        else if (c == '\r') r += "\\r";
        else r += c;
    }
    return r;
}
std::vector<std::string> split(std::string_view s) {
    std::vector<std::string> r(1);
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '|') r.emplace_back();
        else if (s[i] == '\\' && i + 1 < s.size()) {
            const char c = s[++i];
            r.back() += c == 'p' ? '|' : c == 'n' ? '\n' : c == 'r' ? '\r' : c;
        } else r.back() += s[i];
    }
    return r;
}
bool set_value(Values& to, std::string_view name, std::string_view text) {
    const auto p = param(name);
    float v;
    if (!p || *p < P::lowcut_on || *p >= P::voice_pitch || !parse(text, v, -1e6f, 1e6f)) return false;
    to[*p] = std::clamp(v, info(*p).min, info(*p).max);
    return true;
}

bool read_line(Settings& s, std::string_view key, std::string_view v) {
    if (key == "mic") {
        const auto p = split(v);
        Mic m;
        if (p.size() != 3 || !parse(p[0], m.gain_db, -24.0f, 24.0f) || p[1].empty()) return false;
        m.id = p[1]; m.name = p[2];
        s.mics.push_back(m);
        return true;
    }
    if (key == "mine") {                // name|polish|tune|space|uncapped|setting=value|...
        const auto p = split(v);
        Sound d;
        if (p.size() < 5 || p[0].empty() || !parse(p[1], d.polish, 0, 100) || !parse(p[2], d.tune, 0, 100) ||
            !parse(p[3], d.space, 0, 100) || !parse(p[4], d.uncapped)) return false;
        bool fine = true;
        for (size_t i = 5; i < p.size(); ++i) {
            const auto eq = p[i].find('=');
            fine &= eq != std::string::npos && set_value(d.extra, std::string_view(p[i]).substr(0, eq), std::string_view(p[i]).substr(eq + 1));
        }
        s.mine[p[0]] = d;
        return fine;
    }
    if (key == "voice_file") {
        const auto p = split(v);
        Voice f;
        if ((p.size() != 3 && p.size() != 6) || !parse(p[0], f.pitch, -24, 24) || p[1].empty()) return false;      // 3: from before Range
        if (p.size() == 6 && (!parse(p[3], f.range) || !parse(p[4], f.low, 36, 84) || !parse(p[5], f.high, 36, 84) || f.high < f.low + 7)) return false;
        f.path = p[1]; f.name = p[2];
        s.voices.push_back(f);
        return true;
    }
    if (key == "place") {
        const auto p = split(v);
        return s.placed = p.size() == 2 && parse(p[0], s.x, -100000, 100000) && parse(p[1], s.y, -100000, 100000);
    }
    if (key == "on_top") return parse(v, s.on_top);
    if (key == "shortcuts") return parse(v, s.shortcuts);
    if (key == "zoom") return parse(v, s.zoom, 0.5f, 3.0f);
    if (key == "width") return parse(v, s.width, 0, 10000);
    if (key == "voice") return s.voice = split(v)[0], true;
    if (key == "voice_smooth") return parse(v, s.voice_smooth);
    if (key == "voice_only") return parse(v, s.voice_only);
    if (key == "voice_speed") return parse(v, s.voice_speed, 0, 2);
    if (key == "cable") return s.cable = split(v)[0], true;
    if (key == "monitor") return s.monitor = split(v)[0], true;
    if (key == "monitor_gain_db") return parse(v, s.monitor_gain_db, info(P::monitor_gain_db).min, info(P::monitor_gain_db).max);
    if (key == "low_delay") return parse(v, s.low_delay);
    if (key == "on") return parse(v, s.on);
    if (key == "bypass") return parse(v, s.bypass);
    if (key == "sound") return s.sound = split(v)[0], true;
    if (key == "polish") return parse(v, s.polish, -1, 100);
    if (key == "tune") return parse(v, s.tune, -1, 100);
    if (key == "space") return parse(v, s.space, -1, 100);
    if (key == "key_root") return parse(v, s.key_root, -1, 11);
    if (key == "key_minor") return parse(v, s.key_minor, 0, 1);
    if (key == "dark_blue") return parse(v, s.old_look);
    if (key == "segoe") return parse(v, s.segoe);
    if (key == "headphone_note_seen") return parse(v, s.headphone_note_seen);
    if (key == "more_open" || key == "pitch_open" || key == "columns" || key == "old_look") return true;      // from before there were tabs
    if (key == "panel") { int p; return parse(v, p, 0, 9) && (s.panel = Panel(p), true); }
    if (key == "guide_done") return parse(v, s.guide_done);
    if (key.starts_with("edit.")) return set_value(s.edits, key.substr(5), v);
    return false;
}
}

void bring_along(const std::filesystem::path& old_folder, const std::filesystem::path& folder) {
    std::error_code e;
    const auto from = old_folder / "settings.ini", to = folder / "settings.ini";
    if (std::filesystem::exists(to, e) || !std::filesystem::exists(from, e)) return;
    std::filesystem::create_directories(folder, e);
    std::filesystem::copy_file(from, to, e);
}
bool keep_copy(const std::filesystem::path& folder) {
    std::error_code e;
    return std::filesystem::copy_file(folder / "settings.ini", folder / "settings.bad.ini", std::filesystem::copy_options::overwrite_existing, e) && !e;
}

Settings load(const std::filesystem::path& folder, bool* unreadable) {
    const auto file = folder / "settings.ini";
    std::ifstream in;
    for (int tries = 0; tries < 10; ++tries) {       // a virus scanner or backup may be holding it for a moment
        in.open(file, std::ios::binary);
        std::error_code e;
        if (in.is_open() || !std::filesystem::exists(file, e)) break;
        in.clear();
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    if (!in.is_open()) {
        std::error_code e;
        Settings fresh;
        fresh.guide_done = std::filesystem::exists(file, e);
        if (unreadable) *unreadable = fresh.guide_done;
        return fresh;
    }
    const std::string all((std::istreambuf_iterator<char>(in)), {});
    in.close();
    if (!all.starts_with(FIRST_LINE) && std::none_of(std::begin(OLD_FIRST_LINES), std::end(OLD_FIRST_LINES), [&](auto* old) { return all.starts_with(old); })) {
        keep_copy(folder);
        Settings fresh;
        fresh.guide_done = true;
        return fresh;
    }
    bool damaged = false;
    Settings s;
    s.guide_done = true;                             // someone with settings knows the app, unless the file says otherwise
    for (size_t at = all.find('\n'); at < all.size();) {
        size_t end = all.find('\n', at);
        if (end == std::string::npos) end = all.size();
        std::string_view line(all.data() + at, end - at);
        if (line.ends_with('\r')) line.remove_suffix(1);
        const auto eq = line.find('=');
        if (!line.empty() && (eq == line.npos || !read_line(s, line.substr(0, eq), line.substr(eq + 1)))) damaged = true;
        at = end + 1;
    }
    for (auto& b : built_in()) {                     // saved before there was a preset with this name
        auto node = s.mine.extract(b.name);
        if (node.empty()) continue;
        do node.key() += " (mine)"; while (s.mine.contains(node.key()));
        if (s.sound == b.name) s.sound = node.key();
        s.mine.insert(std::move(node));
    }
    if (damaged) keep_copy(folder);                  // what could be read is used, and nothing is lost
    if (!is_built_in(s.sound) && !s.mine.contains(s.sound)) {
        s.sound = "Polished";
        s.polish = s.tune = s.space = -1;
        s.edits.clear();
    }
    if (!s.voice.empty() && std::none_of(s.voices.begin(), s.voices.end(), [&](auto& v) { return v.path == s.voice; })) {
        const auto slash = s.voice.find_last_of("\\/");     // still chosen: turning it off would send the real voice
        std::string name = slash == s.voice.npos ? s.voice : s.voice.substr(slash + 1);
        if (name.ends_with(".pth")) name.resize(name.size() - 4);
        s.voices.push_back({s.voice, name, 0});
    }
    return s;
}

bool save(const std::filesystem::path& folder, const Settings& s) {
    std::error_code e;
    std::filesystem::create_directories(folder, e);
    const auto temp = folder / "settings.tmp", file = folder / "settings.ini";
    {
        std::ofstream o(temp, std::ios::binary);
        o << FIRST_LINE << "\n";
        for (auto& m : s.mics) o << "mic=" << number(m.gain_db) << "|" << escape(m.id) << "|" << escape(m.name) << "\n";
        o << "zoom=" << number(s.zoom) << "\nwidth=" << s.width << "\n";
        if (s.placed) o << "place=" << s.x << "|" << s.y << "\n";
        o << "on_top=" << s.on_top << "\nshortcuts=" << s.shortcuts << "\n";
        for (auto& v : s.voices) o << "voice_file=" << v.pitch << "|" << escape(v.path) << "|" << escape(v.name) << "|" << v.range << "|" << v.low << "|" << v.high << "\n";
        o << "voice=" << escape(s.voice) << "\nvoice_speed=" << s.voice_speed << "\nvoice_smooth=" << s.voice_smooth << "\nvoice_only=" << s.voice_only << "\n";
        o << "cable=" << escape(s.cable) << "\nmonitor=" << escape(s.monitor) << "\nmonitor_gain_db=" << number(s.monitor_gain_db)
          << "\nlow_delay=" << s.low_delay << "\non=" << s.on << "\nbypass=" << s.bypass << "\nsound=" << escape(s.sound)
          << "\npolish=" << s.polish << "\ntune=" << s.tune << "\nspace=" << s.space
          << "\nkey_root=" << s.key_root << "\nkey_minor=" << s.key_minor << "\ndark_blue=" << s.old_look << "\nsegoe=" << s.segoe
          << "\nheadphone_note_seen=" << s.headphone_note_seen << "\npanel=" << int(s.panel) << "\nguide_done=" << s.guide_done << "\n";
        for (auto& [p, v] : s.edits) o << "edit." << info(p).name << "=" << number(v) << "\n";
        for (auto& [name, d] : s.mine) {
            o << "mine=" << escape(name) << "|" << d.polish << "|" << d.tune << "|" << d.space << "|" << d.uncapped;
            for (auto& [p, v] : d.extra) o << "|" << info(p).name << "=" << number(v);
            o << "\n";
        }
        o.flush();
        if (!o) return false;
    }
    return MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}
