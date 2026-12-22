// See run.sh.
#include <stdio.h>
#include "msu_tracks.h"

static int g_checks, g_failed;
static void Is(const char *what, long got, long want) {
  g_checks++;
  if (got == want) return;
  g_failed++;
  printf("FAIL %s: %ld, expected %ld\n", what, got, want);
}

int main(void) {
  // Every bank has the common tracks; track 4 (ambience) and 0 are never a pack's.
  for (int bank = 0; bank <= 0x48; bank += 3) {
    for (int t = 1; t <= 3; t++) Is("common track", MsuTracks_Song((uint8_t)bank, (uint8_t)t), t);
    Is("no track", MsuTracks_Song((uint8_t)bank, 0), 0);
    Is("ambience", MsuTracks_Song((uint8_t)bank, 4), 0);
    Is("past the bank's tracks", MsuTracks_Song((uint8_t)bank, 8), 0);
  }
  Is("title", MsuTracks_Song(0x03, 5), 4);
  Is("Crateria without thunder", MsuTracks_Song(0x06, 7), 7);
  Is("Crateria, middle track", MsuTracks_Song(0x06, 6), 0);
  Is("Upper Norfair", MsuTracks_Song(0x15, 5), 13);
  Is("Lower Maridia", MsuTracks_Song(0x1B, 6), 16);
  Is("statue chamber", MsuTracks_Song(0x24, 6), 21);
  Is("escape", MsuTracks_Song(0x24, 7), 20);
  Is("Ceres", MsuTracks_Song(0x2D, 6), 25);
  Is("Wrecked Ship on", MsuTracks_Song(0x30, 6), 27);
  Is("ending", MsuTracks_Song(0x3C, 5), 30);
  Is("last bank", MsuTracks_Song(0x48, 5), 10);
  Is("no such bank", MsuTracks_Song(0x4B, 5), 0);
  Is("not a bank", MsuTracks_Song(0x16, 5), 0);
  Is("track 127", MsuTracks_Song(0x15, 127), 0);
  // Every song of a pack is reached by some bank and track, and only those numbers.
  unsigned seen = 0;
  for (int bank = 0; bank < 256; bank++)
    for (int t = 0; t < 256; t++) {
      const int n = MsuTracks_Song((uint8_t)bank, (uint8_t)t);
      if (n < 0 || n > kMsuSongs) Is("song in range", n, 0);
      else seen |= 1u << n;
    }
  Is("all songs reached", (long)seen, 0x7fffffff);
  Is("fanfare loops", MsuTracks_Loops(2), 0);
  Is("ending loops", MsuTracks_Loops(30), 0);
  Is("Brinstar loops", MsuTracks_Loops(11), 1);

  Is("pack name", MsuTracks_FromFileName("supermetroid_msu1-12.pcm"), 12);
  Is("upper case", MsuTracks_FromFileName("SM-07.PCM"), 7);
  Is("number only", MsuTracks_FromFileName("3.pcm"), 3);
  Is("underscore", MsuTracks_FromFileName("sm_30.pcm"), 30);
  Is("song 0", MsuTracks_FromFileName("sm-0.pcm"), 0);
  Is("song 31", MsuTracks_FromFileName("sm-31.pcm"), 0);
  Is("name ending in a digit", MsuTracks_FromFileName("msu1.pcm"), 0);
  Is("too many digits", MsuTracks_FromFileName("sm-0012.pcm"), 0);
  Is("no number", MsuTracks_FromFileName("theme.pcm"), 0);
  Is("another file", MsuTracks_FromFileName("sm-12.msu"), 0);
  Is("only the extension", MsuTracks_FromFileName(".pcm"), 0);

  uint32_t loop = 0;
  Is("header", MsuTracks_Header((const uint8_t *)"MSU1\x44\xac\x00\x80", &loop), 1);
  Is("loop point", (long)loop, (long)0x8000ac44u);
  Is("a wav", MsuTracks_Header((const uint8_t *)"RIFF1234", &loop), 0);
  printf("msu_tracks_test: %d checks, %d failed\n", g_checks, g_failed);
  return g_failed != 0;
}
