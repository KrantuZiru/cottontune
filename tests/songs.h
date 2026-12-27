// Made-up songs: chords, bass, a tune and drums.
#pragma once
#include "signals.h"

struct SongKind {
    int root = 0, minor = 0;
    float cents = 0;                 // tuned away from A = 440
    float drums = 0.1f;              // how loud
    unsigned seed = 1;               // picks the chords and the tune
};
Vec song(const SongKind&, float seconds);
