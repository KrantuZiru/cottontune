#include <algorithm>
#include <map>
#include "app/model.h"
#include "check.h"
#include "dsp/pitch.h"
#include "model_rig.h"

static std::vector<float> sung(AppRig& r, float seconds, bool after = false) {
    r.engine->sung();
    std::vector<float> all;
    for (float t = 0; t < seconds; t += 0.033f) { r.fake->run(0.033); for (auto s : r.engine->sung()) all.push_back(after ? s.after : s.before); }
    return all;
}
static float middle(std::vector<float> v) { if (v.empty()) return -1; std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end()); return v[v.size() / 2]; }

TEST(pitch_comes_every_10_ms) {
    AppRig r;
    r.app->set_on(true);
    r.fake->run(1);
    const auto v = sung(r, 2);
    CHECK_NEAR(double(v.size()), 200, 6);
    CHECK_NEAR(cents(middle(v), 440), 0, 3);
}

TEST(pitch_is_heard_with_every_effect_off_and_before_autotune) {
    AppRig r;
    r.fake->feed("mic", voice(229, 1));                 // 70 cents above A3, or 30 below A#3
    r.app->set_on(true);
    for (P p : {P::tune_on, P::layers_on}) r.app->edit(p, 0);
    r.fake->run(1);
    CHECK_NEAR(cents(middle(sung(r, 1)), 229), 0, 5);
    r.app->choose_sound("Hard tune");
    r.fake->run(1);
    CHECK_NEAR(cents(middle(sung(r, 1)), 229), 0, 5);
    r.app->set_bypass(true);
    r.fake->run(1);
    CHECK_NEAR(cents(middle(sung(r, 1)), 229), 0, 5);
}

TEST(pitch_is_zero_when_not_singing) {
    AppRig r;
    r.fake->feed("mic", noise(1, -70));
    r.app->set_on(true);
    r.fake->run(1);
    CHECK(middle(sung(r, 1)) == 0);
}

TEST(pitch_that_nobody_collects_does_no_harm) {
    AppRig r;
    r.app->set_on(true);
    r.fake->run(60);                                    // the window was stuck for a minute
    std::vector<float> v;
    for (auto s : r.engine->sung()) v.push_back(s.before);
    CHECK(v.size() >= 100 && v.size() <= 1000);
    CHECK_NEAR(cents(middle(v), 440), 0, 3);
    CHECK(r.engine->sung().empty());
}

TEST(pitch_after_tuning_is_the_pitch_others_hear) {
    AppRig r;
    r.fake->feed("mic", voice(229, 1));                 // 70 cents above A3
    r.app->set_on(true);
    for (P p : {P::reverb_on, P::echo_on, P::layers_on}) r.app->edit(p, 0);
    for (auto [amount, ms] : {std::pair{1.0f, 0.0f}, {0.6f, 100.0f}, {0.0f, 0.0f}}) {
        r.app->edit(P::tune_on, 1);
        r.app->edit(P::tune_amount, amount);
        r.app->edit(P::tune_ms, ms);
        r.fake->run(2);
        r.fake->heard("cable");
        const float after = middle(sung(r, 1, true));
        CHECK_NEAR(cents(after, pitch_hz(left(r.fake->heard("cable")))), 0, 4);
        CHECK_NEAR(cents(after, 233.08f), -30 * (1 - amount), 5);
    }
}
TEST(pitch_after_tuning_is_the_same_when_nothing_tunes) {
    AppRig r;
    r.fake->feed("mic", voice(229, 1));
    r.app->set_on(true);
    r.app->choose_sound("Hard tune");
    r.fake->run(1);
    r.app->edit(P::tune_on, 0);
    r.fake->run(1);
    CHECK_NEAR(cents(middle(sung(r, 1, true)), 229), 0, 5);
    r.app->edit(P::tune_on, 1);
    r.app->set_bypass(true);
    r.fake->run(1);
    CHECK_NEAR(cents(middle(sung(r, 1, true)), 229), 0, 5);
    r.fake->feed("mic", silence(1));
    r.fake->run(1);
    CHECK(middle(sung(r, 1, true)) == 0);
}
TEST(pitch_after_tuning_follows_the_new_voice) {
    AppRig r;
    r.fake->feed("mic", voice(229, 1));
    r.app->set_on(true);
    r.app->choose_sound("Natural");                     // no autotune
    r.app->load_voice(r.pth("a.pth"));
    CHECK(r.ready());
    r.app->set_voice_pitch(12);
    r.sing(1);
    CHECK_NEAR(r.app->tuned().midi - r.app->sung().midi, 12, 0.05);
    r.app->choose_sound("Hard tune");
    r.sing(1);
    CHECK_NEAR(r.app->tuned().midi, 70, 0.05);          // A#3 an octave up
    CHECK(r.app->tuned_trail().size() == r.app->trail().size());
    CHECK_NEAR(cents(r.knobs->last_hz, 466.16f), 0, 5); // what the model is really told to sing
    r.knobs->stuck = true;
    r.app->set_voice_speed(1);
    CHECK(wait_for(r.engine->voice(), VoiceStage::loading));
    r.run(1);
    CHECK(!r.app->tuned().singing && r.app->sung().singing);          // others hear silence
}
TEST(one_step_up_is_a_new_note_after_tuning) {
    AppRig r;
    Vec up = voice(220, 1);                             // A3, then A#3
    const Vec second = voice(233.08f, 1);
    up.insert(up.end(), second.begin(), second.end());
    r.fake->feed("mic", up);
    r.app->choose_sound("Hard tune");
    r.app->set_on(true);
    r.run(3.8);
    CHECK_OP(r.app->tuned().held, <, 1.05f);
    CHECK(r.app->tuned().kind == SungNote::rock_steady);
}
