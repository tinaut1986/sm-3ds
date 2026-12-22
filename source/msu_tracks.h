#pragma once
// MSU-1 music packs for Super Metroid (P4.27): which numbered song each of the game's music tracks is, and which
// file of the pack holds it. No console code here: tools/msu-tracks-test checks it on the host.
#include <stdbool.h>
#include <stdint.h>

enum { kMsuSongs = 30 };   // songs are 1..kMsuSongs, as DarkShock's MSU-1 patch numbers them

// The song for `track` (what the game sends the sound driver, 1-127) with the music bank `bank` (music_data_index,
// a multiple of 3) loaded; 0 = the original plays it (ambience, alarms, a track the packs have nothing for).
int MsuTracks_Song(uint8_t bank, uint8_t track);

// Whether the song starts again when it ends (fanfares and the ending do not).
bool MsuTracks_Loops(int song);

// The song a file name holds: "anything-12.pcm", "anything_12.pcm" or "12.pcm" -> 12; 0 when it is none of a pack.
int MsuTracks_FromFileName(const char *name);

// A .pcm's 8-byte header: "MSU1" and the loop point in stereo frames. False when it is not one.
bool MsuTracks_Header(const uint8_t header[8], uint32_t *loop_frame);
