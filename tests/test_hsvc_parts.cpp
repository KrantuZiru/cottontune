// Adding what HSVC voices need: fetching two public files and putting the parts together from them
#include <cstring>
#include "app/part_adder.h"
#include "app/view.h"
#include "check.h"
#include "model_rig.h"
#include "voice/hsvc_parts.h"
namespace fs = std::filesystem;
namespace {
const fs::path NUMBERS = "tests/data/numbers.pth";
void write(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }
std::string read(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
Vec floats(const fs::path& p) { const std::string s = read(p); Vec v(s.size() / 4); std::memcpy(v.data(), s.data(), v.size() * 4); return v; }

// The small parts, as the voice-changer download has them, for one or two files
void outlines(const fs::path& folder, const char* part = "hsvc_words") {
    write(folder / "hsvc_sing.txt", "x\n");
    write(folder / (std::string(part) + "_recipe.txt"), "size 24\ncopy 0 a\n");
}
PublicFile file(const char* part = "hsvc_words", const char* name = "one.bin") {
    return {name, part, "https://example.invalid/", sha256(NUMBERS), fs::file_size(NUMBERS)};
}
struct Web {                                             // a pretend one
    std::string all = read(NUMBERS);
    std::atomic<int> calls{0};
    std::atomic<uint64_t> cut{1u << 30};                 // the connection breaks here, once
    std::atomic<bool> hold{false}, down{false};
    PartAdder::Fetch fetch() {
        return [this](const PublicFile&, const fs::path& to, const std::function<bool(uint64_t)>& so_far) {
            ++calls;
            if (down) throw LoadError{"No internet."};
            const uint64_t before = fs::exists(to) ? fs::file_size(to) : 0;
            std::ofstream f(to, std::ios::binary | std::ios::app);
            for (uint64_t at = before; at < all.size(); at += 64) {
                if (at >= cut) { cut = 1u << 30; throw LoadError{"The connection broke."}; }
                f << all.substr(at, 64);
                f.flush();
                do { if (!so_far(at + 64)) return; std::this_thread::sleep_for(std::chrono::milliseconds(hold ? 5 : 0)); } while (hold);
            }
        };
    }
};
bool ends(PartAdder& a) { for (int i = 0; i < 2000 && a.busy(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5)); return !a.busy(); }
}

TEST(parts_are_put_together_as_the_recipe_says) {
    Temp t;
    write(t.dir / "p_recipe.txt", "size 100\ncopy 0 b\nflip 16 a\nrows 40 a 1 2\nnorm 52 w.g w.v\nfuse 68 c.0.weight c.1\nhere 92 4 8\n");
    write(t.dir / "p_start.bin", std::string("....") + std::string("\0\0\x80\x3f\0\0\0\x40", 8));
    build_hsvc_part(t.dir, "p", NUMBERS, [] { return true; });
    const Vec want = {10, 11, 12, 13, 0, 3, 1, 4, 2, 5, 3, 4, 5, 6, 4, 8, 0, 1, 2, 6, 8, 0, 0, 1, 2}, got = floats(t.dir / "p.bin");
    CHECK(got.size() == want.size());
    for (size_t i = 0; i < want.size(); ++i) CHECK_NEAR(got[i], want[i], 1e-5);
}
TEST(a_bad_recipe_or_file_leaves_no_part_behind) {
    Temp t;
    const auto why = [&](const char* recipe, const fs::path& from) {
        write(t.dir / "p_recipe.txt", recipe);
        try { build_hsvc_part(t.dir, "p", from, [] { return true; }); } catch (const LoadError& e) { return e.text; }
        return std::string();
    };
    for (const char* bad : {"", "size 24\ncopy 0 nothing\n", "size 24\ncopy 8 a\n", "size 24\nrows 0 a 1 3\n", "size 24\nrun 0 a\n", "size 24\nnorm 0 a b\n", "size 24\nfuse 0 b c.1\n", "size 24\nhere 0 0 8\n", "size 24\ncopy -4 a\n"})
        CHECK(!why(bad, NUMBERS).empty());
    CHECK(!why("size 24\ncopy 0 a\n", "tests/data/old.pth").empty());
    CHECK(!fs::exists(t.dir / "p.bin") && !fs::exists(t.dir / "p.bin.new"));
    CHECK(why("size 24\ncopy 0 a\n", NUMBERS).empty() && fs::exists(t.dir / "p.bin"));
}
TEST(the_app_knows_which_hsvc_parts_are_there) {
    Temp t;
    CHECK(hsvc_parts(t.dir) == HsvcParts::none);         // a download from before HSVC could be added
    outlines(t.dir, "hsvc_words");
    outlines(t.dir, "hsvc_pitch");
    CHECK(hsvc_parts(t.dir) == HsvcParts::missing);
    write(t.dir / "hsvc_words.bin", std::string(24, 'x'));
    write(t.dir / "hsvc_pitch.bin", std::string(20, 'x'));
    CHECK(hsvc_parts(t.dir) == HsvcParts::missing);      // cut short
    write(t.dir / "hsvc_pitch.bin", std::string(24, 'x'));
    CHECK(hsvc_parts(t.dir) == HsvcParts::ready);
}
TEST(sha256_is_the_usual_one) {
    Temp t;
    write(t.dir / "abc", "abc");
    CHECK(sha256(t.dir / "abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}
TEST(adding_parts_fetches_checks_builds_and_tidies_up) {
    Temp t; Web web;
    outlines(t.dir);
    PartAdder a(t.dir, {web.fetch(), {file()}, 1});
    a.start();
    CHECK(ends(a) && a.error().empty());
    CHECK((floats(t.dir / "hsvc_words.bin") == Vec{0, 1, 2, 3, 4, 5}));
    CHECK(!fs::exists(t.dir / "one.bin") && !fs::exists(t.dir / "one.bin.part"));
    a.start();
    CHECK(ends(a) && web.calls == 1);                    // nothing left to do
}
TEST(a_broken_connection_carries_on_where_it_was) {
    Temp t; Web web;
    outlines(t.dir);
    web.cut = 256;
    PartAdder a(t.dir, {web.fetch(), {file()}, 1});
    a.start();
    CHECK(ends(a) && a.error().empty() && web.calls == 2 && fs::exists(t.dir / "hsvc_words.bin"));
}
TEST(without_internet_adding_parts_says_so_and_can_try_again) {
    Temp t; Web web;
    outlines(t.dir);
    web.down = true;
    PartAdder a(t.dir, {web.fetch(), {file()}, 1});
    a.start();
    CHECK(ends(a) && a.error().find("No internet.") != std::string::npos);
    web.down = false;
    a.start();
    CHECK(ends(a) && a.error().empty() && fs::exists(t.dir / "hsvc_words.bin"));
}
TEST(a_changed_download_is_thrown_away) {
    Temp t; Web web;
    outlines(t.dir);
    web.all[100] ^= 1;
    PartAdder a(t.dir, {web.fetch(), {file()}, 1});
    a.start();
    CHECK(ends(a) && !a.error().empty());
    CHECK(!fs::exists(t.dir / "hsvc_words.bin") && !fs::exists(t.dir / "one.bin.part"));
}
TEST(files_fetched_by_hand_are_used_and_kept) {
    Temp t; Web web;
    outlines(t.dir);
    fs::copy_file(NUMBERS, t.dir / "one.bin");
    PartAdder a(t.dir, {web.fetch(), {file()}, 1});
    a.start();
    CHECK(ends(a) && a.error().empty() && web.calls == 0);
    CHECK(fs::exists(t.dir / "hsvc_words.bin") && fs::exists(t.dir / "one.bin"));
}
TEST(stopping_or_closing_keeps_what_was_fetched) {
    Temp t; Web web;
    outlines(t.dir);
    web.hold = true;
    { PartAdder a(t.dir, {web.fetch(), {file()}, 1}); a.start(); while (!fs::exists(t.dir / "one.bin.part")) std::this_thread::yield(); CHECK(a.busy()); a.stop(); CHECK(ends(a) && a.error().empty()); a.start(); }
    CHECK(fs::exists(t.dir / "one.bin.part") && !fs::exists(t.dir / "hsvc_words.bin"));
}
TEST(too_little_room_is_said_before_fetching) {
    Temp t; Web web;
    outlines(t.dir);
    auto f = file();
    f.size = 1ull << 60;
    PartAdder a(t.dir, {web.fetch(), {f}, 1});
    a.start();
    CHECK(ends(a) && web.calls == 0 && a.error().find("free") != std::string::npos);
}

namespace {
Button* named(View& v, const std::string& text) {
    for (auto& c : v.controls()) if (auto* b = dynamic_cast<Button*>(c.get()); b && b->visible && b->text == text) return b;
    return nullptr;
}
bool shown(View& v, const std::string& text) {
    for (auto& c : v.controls()) if (auto* l = dynamic_cast<Label*>(c.get()); l && l->visible && l->text.find(text) != std::string::npos) return true;
    return false;
}
}
TEST(the_voices_page_adds_hsvc_parts_with_one_button) {
    AppRig r; Web web;
    outlines(r.voice_folder, "hsvc_words");
    outlines(r.voice_folder, "hsvc_pitch");
    r.parts = {web.fetch(), {file("hsvc_words", "one.bin"), file("hsvc_pitch", "two.bin")}, 1};
    web.hold = true;
    r.relaunch();
    r.app->set_panel(Panel::voices);
    View v(*r.app);
    CHECK(named(v, "Add HSVC parts") && shown(v, "Hugging Face") && web.calls == 0);       // nothing by itself
    named(v, "Add HSVC parts")->click();
    v.sync();
    CHECK(named(v, "Stop") && shown(v, "Downloading"));
    web.hold = false;
    for (int i = 0; i < 1000 && r.app->hsvc() != HsvcParts::ready; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(5)); r.run(0.04); }
    v.sync();
    CHECK(r.app->hsvc() == HsvcParts::ready && r.says("HSVC voices"));
    CHECK(!named(v, "Add HSVC parts") && !named(v, "Stop"));
}
TEST(a_voice_that_waited_for_the_parts_starts_when_they_are_there) {
    AppRig r; Web web;
    outlines(r.voice_folder, "hsvc_words");
    outlines(r.voice_folder, "hsvc_pitch");
    r.parts = {web.fetch(), {file("hsvc_words", "one.bin"), file("hsvc_pitch", "two.bin")}, 1};
    r.relaunch();
    const auto pth = r.voice_folder / "hers.pth";
    r.app->load_voice(pth);                                // fails, as an HSVC voice does before the parts are there
    CHECK(wait_for(r.engine->voice(), VoiceStage::failed));
    write(pth, "a voice");
    r.app->add_hsvc_parts();
    for (int i = 0; i < 1000 && r.app->hsvc() != HsvcParts::ready; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(5)); r.run(0.04); }
    CHECK(r.ready());
}
