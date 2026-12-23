#pragma once
// OPTIONS -> SOUND -> MSU-1 MUSIC (P4.27): the songs of an MSU-1 pack the player puts in the data folder's msu/,
// played from the SD card instead of the sound driver's. The driver goes on with the effects, and with any song the
// pack has no file for. A thread reads the file into a ring that NDSP plays on a channel of its own: the DSP does
// the resampling and the mix, so it costs the game next to nothing.
#include <stdbool.h>

// Main thread, once NDSP is up. Looks for the pack when `on`.
void MsuMusic_Init(bool on);
void MsuMusic_Exit(void);        // before ndspExit

// The option. On looks for the files again, so a pack copied over FTP needs no restart.
void MsuMusic_Set(bool on);
bool MsuMusic_On(void);
int MsuMusic_SongCount(void);    // songs of the pack found, 0 = none

// Main thread, once per iteration: the sound held (the port's PAUSE, AUDIO off) and the volumes, in %.
void MsuMusic_Frame(bool held, int volume, int music_volume);

// For the debug log: the song playing (0 none), blocks read, the slowest read in ms and how many times the ring ran
// dry (a gap in the music) since the last call.
typedef struct { int song, reads, dry; float slowest_ms; } MsuMusicStats;
MsuMusicStats MsuMusic_TakeStats(void);
