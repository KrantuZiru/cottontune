// The gate at the end: silence for others while you aren't singing, without cutting into the song.
#include "app/sounds.h"
#include "check.h"
#include "dsp/clean.h"
#include "signals.h"

struct Gated : Params {
    explicit Gated(float db = -40) { set(P::out_gate_on, 1); set(P::out_gate_db, db); }
};

TEST(out_gate_silences_what_the_first_gate_lets_through) {
    Gated p;
    p.set(P::comp_on, 1); p.set(P::comp_amount, 0.8f);                   // which makes quiet noise louder
    const Vec in = join({voice(220, 1), noise(3, -62)});
    CHECK_OP(level_db(part(left(render(p, in).main), 2.5f, 3.9f)), <, -90);
    p.set(P::out_gate_on, 0);
    CHECK_OP(level_db(part(left(render(p, in).main), 2.5f, 3.9f)), >, -65);
}

TEST(out_gate_leaves_singing_alone) {
    Gated p;
    for (float db : {-12.0f, -30.0f, -40.0f}) {                          // loud, soft and very soft
        const Vec in = voice(220, 3, db);
        const float with = level_db(part(left(render(p, in).main), 0.5f, 2.9f));
        CHECK_NEAR(with, level_db(part(in, 0.5f, 2.9f)), 0.5);
    }
}

TEST(out_gate_opens_without_eating_the_start) {
    const Gated p;
    const Vec in = join({silence(1), voice(220, 0.5f)}), out = left(render(p, in).main);
    Params open;
    const Vec plain = left(render(open, in).main);
    CHECK_NEAR(level_db(part(out, 1.0f, 1.03f)), level_db(part(plain, 1.0f, 1.03f)), 1);
}

TEST(out_gate_lets_echo_and_reverb_ring_out) {
    Gated p;
    p.set(P::reverb_on, 1); p.set(P::reverb_mix, 0.35f); p.set(P::reverb_size, 0.75f);
    p.set(P::echo_on, 1); p.set(P::echo_ms, 380); p.set(P::echo_repeat, 0.35f); p.set(P::echo_mix, 0.19f);
    const Vec in = join({voice(220, 1), silence(6)});
    const Vec with = left(render(p, in).main);
    p.set(P::out_gate_on, 0);
    const Vec without = left(render(p, in).main);
    for (float t = 1; t < 6; t += 0.1f) {
        const float ring = level_db(part(without, t, t + 0.1f));
        if (ring > -47) CHECK_NEAR(level_db(part(with, t, t + 0.1f)), ring, 0.5);
    }
    CHECK_OP(level_db(part(with, 6.5f, 6.9f)), <, -90);
    float before = 0;                                                    // and it fades away instead of stopping
    for (float t = 1.5f; t < 6; t += 0.05f) {
        const float now = level_db(part(with, t, t + 0.05f));
        if (before > -70 && before < -40) CHECK_OP(before - now, <, 14);
        before = now;
    }
}

TEST(out_gate_does_not_flicker_or_move_the_sides_apart) {
    Gated p;
    p.set(P::reverb_on, 1); p.set(P::reverb_mix, 0.3f);
    const Vec in = join({noise(8, -50)});                                // hiss right at its level
    const Out o = render(p, in);
    const Vec l = left(o.main);
    int changes = 0;
    bool open = false;
    for (float t = 3; t < 7.9f; t += 0.05f) {
        const bool now = level_db(part(l, t, t + 0.05f)) > -70;
        changes += now != open;
        open = now;
    }
    CHECK_OP(changes, <=, 1);
}

TEST(bypass_skips_the_out_gate) {
    Gated p(-20);
    p.set(P::bypass, 1);
    const Vec in = sine(440, 2, -40);
    CHECK_NEAR(level_db(part(left(render(p, in).main), 1, 1.9f)), -40, 0.5);
}

TEST(every_sound_has_the_out_gate_on) {
    for (auto& [group, name, about, sound] : built_in()) {
        const auto v = resolve(sound, {}, -1, 0).values;
        CHECK(v.at(P::out_gate_on) == 1);
        CHECK(v.at(P::out_gate_db) == -40);
    }
}
// What one real room did: noise around -44 dB that swells past the first gate now and then, between phrases at -20 dB and up.
TEST(a_restless_room_stays_silent_between_phrases) {
    for (const char* name : {"Natural", "Polished"}) {
        Params p;
        for (auto& [group, n, about, sound] : built_in()) if (n == name) for (auto& [k, v] : resolve(sound, {}, -1, 0).values) p.set(k, v);
        Vec in = noise(14, -56);                                         // peaks around -44 dB
        for (size_t i = 0; i < in.size(); ++i) in[i] *= db_to_gain(5 * std::sin(6.2832f * 0.7f * float(i) / SR));
        for (float at : {3.0f, 10.0f}) {
            const Vec song = voice(220, 2, -24);
            for (size_t i = 0; i < song.size(); ++i) in[size_t(at * SR) + i] += song[i];
        }
        const Vec out = left(render(p, in).main);
        int heard = 0;
        for (float t = 7; t < 9.9f; t += 0.05f) heard += level_db(part(out, t, t + 0.05f)) > -75;
        CHECK_OP(heard, <=, 3);
        for (float t = 3.2f; t < 4.9f; t += 0.1f) CHECK_OP(level_db(part(out, t, t + 0.1f)), >, -30);
        p.set(P::out_gate_on, 0);
        const Vec before = left(render(p, in).main);
        int then = 0;
        for (float t = 7; t < 9.9f; t += 0.05f) then += level_db(part(before, t, t + 0.05f)) > -75;
        CHECK_OP(then, >, 20);                                           // without it the room comes through
    }
}
