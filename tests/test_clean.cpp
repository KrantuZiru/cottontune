#include "check.h"
#include "signals.h"
#include "dsp/clean.h"

// Level change for a steady tone, once settled.
static float change(const Params& p, float hz, float db) {
    return level_db(part(left(render(p, sine(hz, 1.5f, db)).main), 0.7f, 1.4f)) - db;
}

TEST(lowcut) {
    Params p;
    p.set(P::lowcut_on, 1); p.set(P::lowcut_hz, 90);
    CHECK_OP(change(p, 40, -12), <=, -12);
    CHECK_NEAR(change(p, 300, -12), 0, 1);
}

TEST(gate) {
    Params p;
    p.set(P::gate_on, 1); p.set(P::gate_db, -50);
    const Vec hiss = noise(2, -65);
    CHECK_OP(level_db(part(left(render(p, hiss).main), 1, 1.9f)), <=, -85);
    CHECK_NEAR(change(p, 440, -30), 0, 0.5);
}

TEST(gate_keeps_word_endings) {
    Params p;
    p.set(P::gate_on, 1); p.set(P::gate_db, -50);
    Vec in = sine(300, 1, -20);
    const Vec tail = sine(300, 0.3f, 0);                      // -20 dB falling to -50 dB in 300 ms
    for (size_t i = 0; i < tail.size(); ++i) in.push_back(tail[i] * db_to_gain(-20 - 30 * float(i) / float(tail.size())));
    const Vec out = left(render(p, in).main);
    for (float t = 1.0f; t < 1.27f; t += 0.02f)
        CHECK_NEAR(level_db(part(out, t, t + 0.02f)), level_db(part(in, t, t + 0.02f)), 1.5);
}

// A room whose hiss sits right at the gate must not flicker in and out, and soft singing must still get through.
TEST(gate_stays_shut_on_room_noise_near_its_level) {
    for (float room : {-62.0f, -58.0f, -55.0f}) {              // peaks about 10 dB higher, around the -50 dB setting
        Params p;
        p.set(P::gate_on, 1); p.set(P::gate_db, -50);
        Vec in = noise(20, room);
        for (size_t i = 0; i < in.size(); ++i) in[i] *= db_to_gain(2 * std::sin(6.2832f * 0.4f * float(i) / SR));   // rooms are never steady
        const Vec song = sine(300, 3, -38);
        for (size_t i = 0; i < song.size(); ++i) in[size_t(12 * SR) + i] += song[i];
        const Vec out = left(render(p, in).main);
        int open = 0;
        for (float t = 6; t < 11.9f; t += 0.05f) open += level_db(part(out, t, t + 0.05f)) > room - 15;
        for (float t = 16; t < 19.9f; t += 0.05f) open += level_db(part(out, t, t + 0.05f)) > room - 15;
        CHECK_OP(open, <=, 4);                                 // of 197 moments without singing
        for (float t = 12.1f; t < 14.9f; t += 0.1f) CHECK_NEAR(level_db(part(out, t, t + 0.1f)), level_db(part(in, t, t + 0.1f)), 1);
    }
}

TEST(gate_opens_without_eating_the_start) {
    Params p;
    p.set(P::gate_on, 1);
    const Vec out = left(render(p, join({silence(1), sine(300, 0.5f, -20)})).main);
    CHECK_NEAR(level_db(part(out, 1.010f, 1.030f)), -20, 1.5);
}

TEST(eq_bands) {
    const std::pair<P, float> bands[] = {{P::eq_low, 80}, {P::eq_mid, 500}, {P::eq_high, 10000}};
    for (auto& [band, hz] : bands) {
        Params p;
        p.set(P::eq_on, 1); p.set(band, 6);
        CHECK_NEAR(change(p, hz, -20), 6, 1);
        p.set(band, -6);
        CHECK_NEAR(change(p, hz, -20), -6, 1);
        for (auto& [other, f] : bands) if (other != band) CHECK_NEAR(change(p, f, -20), 0, 1.5);
    }
}

TEST(compressor) {
    Params p;
    p.set(P::comp_on, 1); p.set(P::comp_amount, 0.8f);
    const float loud = -6 + change(p, 440, -6), quiet = -30 + change(p, 440, -30);
    CHECK_OP(loud - quiet, <=, 14);
    CHECK_OP(loud - quiet, >=, 5);
    CHECK_OP(quiet, >=, -30);                                 // make-up lifts the quiet parts
    CHECK_OP(loud, <=, -1);
}

TEST(compressor_at_zero_does_nothing) {
    Params p;
    p.set(P::comp_on, 1);
    CHECK_NEAR(change(p, 440, -6), 0, 0.1);
}

TEST(deesser) {
    Params p;
    p.set(P::deess_on, 1); p.set(P::deess_amount, 1);
    CHECK_OP(change(p, 7000, -15), <=, -4);
    CHECK_NEAR(change(p, 300, -15), 0, 0.5);
    p.set(P::deess_amount, 0);
    CHECK_NEAR(change(p, 7000, -15), 0, 0.5);
}

TEST(warmth) {
    Params p;
    p.set(P::warmth_on, 1); p.set(P::warmth_amount, 1);
    const Vec out = part(left(render(p, sine(300, 1.6f, -12)).main), 0.2f, 1.6f);
    CHECK_NEAR(level_db(out), -12, 1);
    const float extra = band_db(out, 450, 20000) - band_db(out, 250, 350);
    CHECK_OP(extra, >=, -40);
    CHECK_OP(extra, <=, -15);
}

TEST(warmth_does_not_fold_high_notes_back) {
    Params p;
    p.set(P::warmth_on, 1); p.set(P::warmth_amount, 1);
    const Vec out = part(left(render(p, sine(9500, 1.6f, -12)).main), 0.2f, 1.6f);   // 3rd harmonic is above hearing
    CHECK_OP(band_db(out, 100, 9000) - band_db(out, 9300, 9700), <=, -50);
}

TEST(effect_switches_do_not_click) {
    Params p;
    p.set(P::eq_low, 6); p.set(P::eq_high, 6); p.set(P::comp_amount, 0.6f); p.set(P::warmth_amount, 0.5f); p.set(P::deess_amount, 0.7f);
    Chain c(p);
    const Vec in = sine(220, 3, -12);
    Vec all;
    for (int k = 0; k < 60; ++k) {
        for (P s : {P::lowcut_on, P::gate_on, P::eq_on, P::comp_on, P::deess_on, P::warmth_on}) p.set(s, float((k + int(s)) & 1));
        const Vec m = left(render(c, Vec(in.begin() + k * 2400, in.begin() + (k + 1) * 2400)).main);
        all.insert(all.end(), m.begin(), m.end());
    }
    float loudest = 0;
    for (float x : all) loudest = std::max(loudest, std::abs(x));
    CHECK_OP(max_step(all), <=, 1.5f * loudest * 2 * 3.14159f * 220 / SR);
}
