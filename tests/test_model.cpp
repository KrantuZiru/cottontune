#include "model_rig.h"

TEST(first_launch_is_off_unmuted_monitor_off) {
    AppRig r;
    r.run(0.5);
    CHECK(!r.app->settings().on);
    CHECK(!r.app->muted());
    CHECK(!r.app->monitoring());
    CHECK(r.fake->times_opened("mic") == 0);
    CHECK(r.app->mic_id() == "mic");
    CHECK(r.app->cable_id() == "cable");
    CHECK(r.app->monitor_id() == "phones");     // a headset is a better guess than a TV
}

TEST(on_sends_voice_to_cable) {
    AppRig r;
    r.app->set_on(true);
    r.run(2);
    CHECK_NEAR(pitch_hz(r.tail("cable", 0.5f)), 440, 1);
    CHECK_OP(r.app->in_level(), >, -14);
    CHECK_OP(r.app->status().delay_ms, >, 1);
    r.app->set_on(false);
    r.run(0.5);
    r.fake->heard("cable");
    r.run(0.5);
    CHECK(r.fake->heard("cable").empty());      // the cable is let go
}

TEST(monitor_plays_full_sound_by_default) {
    AppRig r;
    r.app->set_monitor(true);
    CHECK(r.engine->params.get(P::monitor_low_delay) == 0);
    CHECK(r.engine->params.get(P::monitor_on) == 1);
    CHECK(!r.app->settings().low_delay);
}

TEST(low_delay_is_saved) {
    AppRig r;
    r.app->set_low_delay(true);
    CHECK(r.engine->params.get(P::monitor_low_delay) == 1);
    r.relaunch();
    CHECK(r.app->settings().low_delay);
    CHECK(r.engine->params.get(P::monitor_low_delay) == 1);
}

TEST(monitor_is_off_after_relaunch) {
    AppRig r;
    r.app->set_on(true);
    r.app->set_monitor(true);
    r.run(0.3);
    r.relaunch();
    r.run(0.3);
    CHECK(!r.app->monitoring());
    CHECK(r.fake->times_opened("phones") == 0);
}

TEST(on_and_bypass_survive_relaunch_but_mute_does_not) {
    AppRig r;
    r.app->set_on(true); r.app->set_bypass(true); r.app->set_mute(true);
    r.relaunch();
    r.run(1);
    CHECK(r.app->settings().on && r.app->settings().bypass);
    CHECK(r.engine->params.on(P::bypass));
    CHECK(!r.app->muted());
    CHECK(r.engine->status().state == Status::running);
}

TEST(unplugged_mic_switches_and_switches_back) {
    AppRig r;
    r.app->choose_mic("mic");
    r.app->set_on(true);
    r.run(1);
    r.fake->remove("mic");
    r.run(1.5);
    CHECK(r.app->mic_id() == "cam");
    CHECK(r.says("Webcam Mic"));
    CHECK_NEAR(pitch_hz(r.tail("cable", 0.5f)), 330, 1);
    r.fake->add({"mic", "Acme Mic", 48000, 1}, false);
    r.run(1.5);
    CHECK(r.app->mic_id() == "mic");
    CHECK(r.says("Acme Mic"));
    CHECK_NEAR(pitch_hz(r.tail("cable", 0.5f)), 440, 1);
}

TEST(chosen_mic_is_remembered) {
    AppRig r;
    r.app->choose_mic("cam");
    CHECK(r.app->mic_id() == "cam");
    r.relaunch();
    CHECK(r.app->mic_id() == "cam");
}

TEST(all_mics_gone_says_so) {
    AppRig r;
    r.app->set_on(true);
    r.run(0.5);
    r.fake->remove("mic"); r.fake->remove("cam");
    r.run(0.5);
    CHECK(r.app->mic_id().empty());
    CHECK(r.says("No microphone"));
}

TEST(missing_cable_message_and_monitor_still_works) {
    AppRig r(false);
    r.run(0.1);
    CHECK(r.app->cable_id().empty());
    CHECK(r.says("VB-CABLE"));
    r.app->set_on(true);
    r.app->set_monitor(true);
    r.run(2);
    CHECK_NEAR(level_db(r.tail("phones", 0.5f)), -18, 4);
}

TEST(lost_headset_turns_hear_myself_off) {
    AppRig r;
    r.app->set_on(true); r.app->set_monitor(true);
    r.run(1);
    r.fake->remove("phones");
    r.run(1);
    CHECK(!r.app->monitoring());
    CHECK(r.says("Hear myself"));
    CHECK(r.fake->times_opened("tv") == 0);     // never jumps to other speakers
}

TEST(monitor_list_never_has_the_cable) {
    AppRig r;
    for (auto& d : r.app->monitors()) CHECK(!is_cable(d));
    for (auto& d : r.app->mics()) CHECK(!is_cable(d));
    r.app->choose_cable("tv");                  // sending to an ordinary output takes it off the other list
    for (auto& d : r.app->monitors()) CHECK(d.id != "tv");
    r.app->choose_monitor("cable");             // refused
    CHECK(r.app->monitor_id() == "phones");
}

TEST(refused_mic_message_is_plain) {
    AppRig r;
    r.fake->refuse("mic", true);
    r.app->set_on(true);
    r.run(0.5);
    CHECK(r.says("Acme Mic"));
    CHECK(r.says("refused"));
    r.fake->refuse("mic", false);
    r.run(5);
    CHECK(!r.says("refused"));                  // gone once the mic works again
    CHECK_NEAR(pitch_hz(r.tail("cable", 0.5f)), 440, 1);
}

TEST(second_copy_is_refused) {
    const wchar_t* name = L"KrantuVoiceTestCopy";
    SingleInstance a(name);
    CHECK(a.first());
    { SingleInstance b(name); CHECK(!b.first()); }
    CHECK(a.first());
}
