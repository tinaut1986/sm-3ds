#include "msu_tracks.h"

#include <ctype.h>
#include <string.h>

// Tracks 1-3 are in every bank: Samus's appearance, the item fanfare and the item room (songs 1-3). Track 4 is
// ambience, always the original's. From 5 on each bank has its own; a row per bank (music_data_index / 3).
enum { kCommonTracks = 3, kFirstOwnTrack = 5, kOwnTracks = 3 };
static const uint8_t kBankSongs[][kOwnTracks] = {
  { 4, 5 },         // 00 title
  { 4, 5 },         // 03 title
  { 6, 0, 7 },      // 06 Crateria, first landing
  { 8, 9 },         // 09 Crateria
  { 10 },           // 0C Samus's ship
  { 11 },           // 0F Brinstar, vegetation
  { 12 },           // 12 Brinstar, red soil
  { 13 },           // 15 Upper Norfair
  { 14 },           // 18 Lower Norfair
  { 15, 16 },       // 1B Maridia
  { 17 },           // 1E Tourian
  { 18 },           // 21 Mother Brain
  { 19, 21, 20 },   // 24 boss 1, the statue's chamber, the escape
  { 22, 23 },       // 27 boss 2, tension
  { 24 },           // 2A miniboss
  { 0, 25 },        // 2D Ceres
  { 26, 27 },       // 30 Wrecked Ship, power off and on
  { 0 },            // 33 ambience
  { 28 },           // 36 theme
  { 29 },           // 39 Samus's death
  { 30 },           // 3C ending
  { 0 },            // 3F "the last Metroid"
  { 0 },            // 42 "is at peace"
  { 22, 23 },       // 45 boss 2
  { 10 },           // 48 Samus's ship, Mother Brain
};

int MsuTracks_Song(uint8_t bank, uint8_t track) {
  if (track >= 1 && track <= kCommonTracks) return track;
  const unsigned row = bank / 3, own = (unsigned)track - kFirstOwnTrack;
  if (track < kFirstOwnTrack || own >= kOwnTracks || bank % 3 || row >= sizeof(kBankSongs) / sizeof(kBankSongs[0])) return 0;
  return kBankSongs[row][own];
}

bool MsuTracks_Loops(int song) {
  return song != 1 && song != 2 && song != 29 && song != 30;
}

int MsuTracks_FromFileName(const char *name) {
  const size_t len = strlen(name);
  if (len < 5) return 0;
  const char *ext = name + len - 4;
  if (ext[0] != '.' || tolower((unsigned char)ext[1]) != 'p' || tolower((unsigned char)ext[2]) != 'c' ||
      tolower((unsigned char)ext[3]) != 'm') return 0;
  const char *p = ext;
  while (p > name && isdigit((unsigned char)p[-1])) p--;
  if (p == ext || ext - p > 3 || (p > name && p[-1] != '-' && p[-1] != '_')) return 0;
  int n = 0;
  for (; p < ext; p++) n = n * 10 + (*p - '0');
  return n >= 1 && n <= kMsuSongs ? n : 0;
}

bool MsuTracks_Header(const uint8_t header[8], uint32_t *loop_frame) {
  if (memcmp(header, "MSU1", 4)) return false;
  *loop_frame = header[4] | header[5] << 8 | header[6] << 16 | (uint32_t)header[7] << 24;
  return true;
}
