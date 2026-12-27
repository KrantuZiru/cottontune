#include <algorithm>
#include "check.h"
#include "model_rig.h"
#include "songs.h"

namespace {
struct SongRig : AppRig {
    SongRig() {
        fake->add_program({"7", "Discord"}, voice(200, 1));
        fake->add_program({"8", "Google Chrome"}, song({9, 1, 0, 0.1f, 3}, 24));       // A minor
        fake->add_program({"9", "VRChat"}, {});
        app->look_for_programs();
    }
    bool text(const std::string& t) const { return app->song_text().find(t) != std::string::npos; }
    void until_done(double most = 70) { for (double t = 0; t < most && app->hearing_song(); t += 0.5) run(0.5); }
};
}

TEST(song_comes_through_the_engine_as_it_was) {
    AppRig r;
    r.fake->add_program({"8", "Player"}, sine(330, 1, -12));
    std::string why;
    CHECK(r.engine->hear("8", why));
    std::vector<float> v;
    for (int i = 0; i < 30; ++i) { r.fake->run(0.033); for (float x : r.engine->song()) v.push_back(x); }
    CHECK_NEAR(double(v.size()), 48000 * 0.99, 1500);
    CHECK_NEAR(pitch_hz(v), 330, 0.5);
    CHECK_NEAR(level_db(v), -12, 0.2);
    r.engine->stop_hearing();
    r.fake->run(0.5);
    CHECK(r.engine->song().empty());
}

TEST(song_that_nobody_collects_does_no_harm) {
    AppRig r;
    r.fake->add_program({"8", "Player"}, sine(330, 1, -12));
    std::string why;
    CHECK(r.engine->hear("8", why));
    r.fake->run(30);
    const auto v = r.engine->song();
    CHECK(v.size() > 48000 && v.size() < 48000 * 5);
    CHECK_NEAR(pitch_hz(v), 330, 0.5);
}

TEST(song_key_is_found_and_used_only_when_asked) {
    SongRig r;
    CHECK(r.app->program_id() == "8");                      // the browser, not the chat or the game
    r.app->listen_to_song();
    CHECK(r.app->hearing_song());
    r.run(5);
    CHECK(r.text("Listening to Google Chrome"));
    r.until_done();
    CHECK(!r.app->hearing_song());
    CHECK(r.app->song_key_known());
    CHECK(r.text("A minor") || r.text("C major"));
    CHECK(r.app->settings().key_root == -1);
    const bool a_minor = r.text("A minor");
    r.app->use_song_key();
    CHECK(r.app->settings().key_root == (a_minor ? 9 : 0) && r.app->settings().key_minor == a_minor);
    CHECK(r.engine->params.get(P::key_root) == float(r.app->settings().key_root));
    CHECK(!r.text("Sounds like"));
}

TEST(song_listening_ends_by_itself_and_lets_go) {
    SongRig r;
    r.app->listen_to_song();
    double t = 0;
    for (; t < 90 && r.app->hearing_song(); t += 0.5) r.run(0.5);
    CHECK_OP(t, >=, 15);
    CHECK_OP(t, <=, 35);
    CHECK(!r.engine->hearing());
}

TEST(song_listening_can_be_stopped) {
    SongRig r;
    r.app->listen_to_song();
    r.run(3);
    CHECK(r.app->hearing_song() && r.engine->hearing());
    r.app->listen_to_song();
    CHECK(!r.app->hearing_song() && !r.engine->hearing() && !r.app->song_key_known());
}

TEST(song_that_is_not_playing_is_said_plainly) {
    SongRig r;
    r.app->choose_program("9");
    r.app->listen_to_song();
    r.run(9);
    CHECK(r.app->hearing_song());
    r.run(3);
    CHECK(!r.app->hearing_song());
    CHECK(r.text("No sound from VRChat"));
}

TEST(talking_gives_no_confident_key) {
    SongRig r;
    // speech glides all the time instead of staying on notes
    r.fake->add_program({"10", "Podcast"}, voice([](float t) { return 130 + 35 * std::sin(2.1f * t) + 20 * std::sin(5.3f * t + 1) + 12 * std::sin(0.37f * t); }, 40));
    r.fake->add_program({"11", "Rain"}, noise(40, -20));
    r.app->look_for_programs();
    for (const char* id : {"10", "11"}) {
        r.app->choose_program(id);
        r.app->listen_to_song();
        CHECK(r.app->hearing_song());
        r.until_done();
        CHECK(!r.app->hearing_song());
        CHECK(r.text("Couldn't tell") || r.text("not sure"));
    }
}

TEST(program_that_closes_while_listening_is_noticed) {
    SongRig r;
    r.app->listen_to_song();
    r.run(3);
    r.fake->close_program("8");
    r.run(0.5);
    CHECK(!r.app->hearing_song());
    CHECK(r.text("Google Chrome was closed"));
}

TEST(everything_on_the_pc_is_a_choice) {
    SongRig r;
    r.fake->add_program({"", "all"}, song({0, 0, 0, 0.1f, 3}, 24));
    CHECK(!r.app->programs().empty() && r.app->programs().back().id.empty());
    r.app->choose_program("");
    r.app->listen_to_song();
    r.until_done();
    CHECK(r.app->song_key_known());
}

TEST(program_choice_survives_a_restart_of_that_program) {
    SongRig r;
    r.app->choose_program("9");
    r.fake->close_program("9");
    r.app->look_for_programs();
    CHECK(r.app->program_id() == "8");
    r.fake->add_program({"33", "VRChat"}, {});
    r.app->look_for_programs();
    CHECK(r.app->program_id() == "33");
}

TEST(listening_to_a_song_leaves_the_voice_alone) {
    SongRig r;
    r.app->choose_sound("Natural");
    r.app->set_on(true);
    r.run(2);
    r.fake->heard("cable");
    r.app->listen_to_song();
    r.run(3);
    CHECK(r.app->hearing_song());
    const Vec v = r.tail("cable", 2);
    CHECK_NEAR(pitch_hz(v), 440, 0.5);
    CHECK(r.app->status().dropouts == 0);
}

TEST(sung_notes_reach_the_window) {
    AppRig r;
    r.app->set_on(true);
    r.run(3);
    CHECK(r.app->sung().singing);
    CHECK_NEAR(r.app->sung().midi, 69, 0.05);
    CHECK(r.app->sung().kind == SungNote::rock_steady);
    CHECK_OP(double(r.app->sung_count()), >, 250);
    CHECK(!r.app->trail().empty() && std::abs(r.app->trail().back() - 69) < 0.05f);
    r.run(12);
    CHECK_OP(double(r.app->trail().size()), <=, 1000);      // it doesn't grow forever
    CHECK_OP(double(r.app->trail().size()), >=, 800);
}

TEST(the_open_drawer_is_remembered) {
    AppRig r;
    CHECK(r.app->settings().panel == Panel::closed);
    r.app->set_panel(Panel::pitch);
    r.relaunch();
    CHECK(r.app->settings().panel == Panel::pitch);
}
