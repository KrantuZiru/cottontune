#include "check.h"
#include "dsp/key.h"
#include "songs.h"

static KeyGuess guess(const Vec& v, int block = 480) {
    KeyFinder f;
    for (size_t i = 0; i < v.size(); i += size_t(block)) f.push(&v[i], int(std::min(v.size() - i, size_t(block))));
    return f.guess();
}
static bool same_notes(const KeyGuess& g, int root, int minor) {     // C major and A minor share theirs
    return g.root >= 0 && (g.minor ? (g.root + 3) % 12 : g.root) == (minor ? (root + 3) % 12 : root);
}

static void every_key(int minor, int from) {
    for (int root = from; root < from + 6; ++root) {
        const KeyGuess g = guess(song({root, minor, 0, 0.1f, unsigned(root)}, 24));
        CHECK(same_notes(g, root, minor));
        CHECK_OP(g.sure, >, 0.2);
    }
}
TEST(key_is_found_in_major_c_to_f) { every_key(0, 0); }
TEST(key_is_found_in_major_fsharp_to_b) { every_key(0, 6); }
TEST(key_is_found_in_minor_c_to_f) { every_key(1, 0); }
TEST(key_is_found_in_minor_fsharp_to_b) { every_key(1, 6); }

TEST(key_names_the_right_home_note_when_the_song_keeps_returning_to_it) {
    const KeyGuess a = guess(song({7, 0, 0, 0.1f, 3}, 24)), b = guess(song({11, 1, 0, 0.1f, 1}, 24));
    CHECK(a.root == 7 && !a.minor);
    CHECK(b.root == 11 && b.minor);
}

TEST(key_is_found_when_the_song_is_tuned_differently) {
    for (float cents : {-45.0f, -30.0f, 20.0f, 40.0f}) CHECK(same_notes(guess(song({9, 1, cents, 0.1f, 1}, 24)), 9, 1));
}

TEST(key_is_found_under_loud_drums) {
    for (unsigned s = 0; s < 4; ++s) CHECK(same_notes(guess(song({int(s) * 3, int(s) % 2, 0, 0.8f, s}, 24)), int(s) * 3, int(s) % 2));
}

TEST(noise_and_silence_have_no_key) {
    CHECK(guess(silence(10)).root == -1);
    for (unsigned s = 1; s <= 5; ++s) {
        const KeyGuess g = guess(noise(16, -12, s));
        CHECK(g.root == -1 || g.sure < 0.2f);
    }
}

TEST(silence_does_not_count_as_listening) {
    KeyFinder f;
    const Vec v = join({silence(5), song({}, 10), silence(5)});
    f.push(v.data(), int(v.size()));
    CHECK_NEAR(f.heard(), 10, 1.0);
}

TEST(key_does_not_depend_on_block_size) {
    const Vec v = song({4, 0, 0, 0.1f, 2}, 8);
    const KeyGuess a = guess(v, 480), b = guess(v, 77);
    CHECK(a.root == b.root && a.minor == b.minor);
    CHECK_NEAR(a.sure, b.sure, 1e-4);
}
