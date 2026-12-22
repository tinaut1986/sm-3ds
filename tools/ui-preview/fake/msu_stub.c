// msu_music.h for the UI preview: the option, with a pack of 27 songs once it is switched on again.
#include "msu_music.h"

static bool g_on = true;
static int g_songs;
void MsuMusic_Init(bool on) { g_on = on; }
void MsuMusic_Exit(void) {}
void MsuMusic_Set(bool on) { g_on = on; if (on) g_songs = 27; }
bool MsuMusic_On(void) { return g_on; }
int MsuMusic_SongCount(void) { return g_songs; }
void MsuMusic_Frame(bool held, int volume, int music_volume) { (void)held; (void)volume; (void)music_volume; }
MsuMusicStats MsuMusic_TakeStats(void) { return (MsuMusicStats){ 0 }; }
