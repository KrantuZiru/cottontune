#include "app/routes.h"
#include "check.h"

static const Device A{"a", "Acme"}, B{"b", "Webcam"}, V{"v", "VR set"};
static const Device CABLE_OUT{"co", "CABLE Output (VB-Audio Virtual Cable)"};
static const Device CABLE_IN{"ci", "CABLE Input (VB-Audio Virtual Cable)"}, CABLE_16{"c16", "CABLE In 16ch (VB-Audio Virtual Cable)"};

TEST(pick_mic_falls_to_next_and_back) {
    const std::vector<Mic> want{{"a", "Acme"}, {"b", "Webcam"}};
    CHECK(pick_mic(want, {V, B, A})->id == "a");
    CHECK(pick_mic(want, {V, B})->id == "b");
    CHECK(pick_mic(want, {V})->id == "v");       // nothing preferred is connected: anything is better than nothing
    CHECK(!pick_mic(want, {}));
    CHECK(pick_mic(want, {V, B, A})->id == "a");
}
TEST(same_name_new_id_still_matches) {
    CHECK(pick_mic({{"old", "Acme"}}, {V, A})->id == "a");
    CHECK(pick_mic({{"b", "Acme"}}, {A, B})->id == "b");   // the id wins over the name
}
TEST(prefer_keeps_gain) {
    std::vector<Mic> m{{"a", "Acme", 1}, {"b", "Webcam", 7}};
    prefer(m, B);
    CHECK(m.size() == 2 && m[0].id == "b" && m[0].gain_db == 7 && m[1].id == "a");
    prefer(m, {"a2", "Acme"});                // same mic in another USB port
    CHECK(m.size() == 2 && m[0].id == "a2" && m[0].gain_db == 1);
    prefer(m, V);
    CHECK(m.size() == 3 && m[0].id == "v" && m[0].gain_db == 0);
}
TEST(cable_never_offered) {
    CHECK(is_cable(CABLE_OUT) && is_cable(CABLE_16) && !is_cable(A));
    CHECK(usable({CABLE_OUT, A, CABLE_IN}).size() == 1);
    CHECK(!pick_mic({{"co", CABLE_OUT.name}}, {CABLE_OUT}));
}
TEST(cable_16ch_not_auto_picked) {
    CHECK(pick_cable("", {A, CABLE_16, CABLE_IN})->id == "ci");
    CHECK(!pick_cable("", {A, CABLE_16}));
    CHECK(pick_cable("c16", {A, CABLE_16, CABLE_IN})->id == "c16");
    CHECK(pick_cable("gone", {A, CABLE_IN})->id == "ci");
}

TEST(loopbacks_are_never_picked_for_you) {
    const Device mix{"m", "Stereo Mix (Realtek Audio)"}, vm{"vm", "Microphone (Voicemod Virtual Audio Device (WDM))"};
    CHECK(!pick_mic({}, {mix, vm}));
    CHECK(pick_mic({}, {mix, vm, B})->id == "b");
    CHECK(pick_mic({{"m", mix.name}}, {A, mix})->id == "m");    // chosen on purpose
    CHECK(pick_mic({}, {{"c", "Headset Microphone (ACME ONE)"}})->id == "c");
}
