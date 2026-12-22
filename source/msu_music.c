#include "msu_music.h"

#include <3ds.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "src/types.h"
#include "src/sm_rtl.h"
#include "src/spc_player.h"

#include "debug_tools.h"
#include "msu_tracks.h"

#define MSU_DIR "msu"

// 8 blocks of 32 KB: 1.5 s of sound. On a 2DS a block takes ~10 ms to read and lasts 186 ms; the slowest read
// measured with the card busy (a download and screenshots at once) was 116 ms.
enum {
  kChannel = 1, kRate = 44100, kFrameBytes = 4, kHeader = 8,
  kBlock = 32 * 1024, kBlocks = 8, kStack = 16 * 1024,
  kMinBytes = 4096,   // shorter than this is not a song
};
// Next to the original's level: packs are mastered near full scale and the game's own output peaks at -15 dBFS, which
// VOLUME's default (200 %) doubles.
#define kPackGain 0.5f

static char *g_files[kMsuSongs + 1];     // the pack's file names, NULL = none. Changed only while nothing plays
static bool g_bad[kMsuSongs + 1];        // could not be played: the original plays it
static int g_count;
static bool g_on = true, g_ready;   // on by default: without a pack nothing changes

static Thread g_thread;
static LightEvent g_wake;
static volatile bool g_quit;
// The request, main thread -> reader: the song wanted (0 = none) and a number that changes with each one.
static LightLock g_lock;
static int g_want;
static u32 g_request;
static bool g_idle = true;               // the reader has nothing open and has seen the last request
static volatile bool g_finished;         // the song wanted does not loop and has ended
static volatile bool g_failed;           // a file turned out unusable: ask the game for the song again
static volatile bool g_held;
static volatile float g_level = kPackGain;

static u8 *g_mem;                        // linear memory, kBlocks blocks
static ndspWaveBuf g_buf[kBlocks];

static volatile int g_stat_song, g_stat_reads, g_stat_dry;
static volatile u64 g_stat_slowest;

// ---- the reader thread --------------------------------------------------------------------------

typedef struct {
  int fd, song, next;
  u32 pos, bytes, loop_byte;   // in the sound data, after the header
  bool loops, ended, started;
} Stream;

static void SetMix(float level) {
  float mix[12] = { 0 };
  mix[0] = mix[1] = level;
  ndspChnSetMix(kChannel, mix);
}

static int Queued(void) {
  int n = 0;
  for (int i = 0; i < kBlocks; i++) n += g_buf[i].status == NDSP_WBUF_QUEUED || g_buf[i].status == NDSP_WBUF_PLAYING;
  return n;
}

static void Close(Stream *st) {
  if (st->fd < 0) return;
  if (Queued() && !g_held)
    for (int i = 3; i >= 0; i--) {   // ~20 ms down to silence: a cut would click
      SetMix(g_level * (float)i / 4);
      svcSleepThread(5000000LL);
    }
  ndspChnWaveBufClear(kChannel);
  svcSleepThread(15000000LL);        // the DSP lets go of the buffers on its next frames
  close(st->fd);
  st->fd = -1;
  g_stat_song = 0;
}

static bool Open(Stream *st, int song) {
  char path[300];
  u8 header[kHeader];
  uint32_t loop;
  struct stat info;
  snprintf(path, sizeof(path), MSU_DIR "/%s", g_files[song]);
  const int fd = open(path, O_RDONLY);
  if (fd < 0) return false;
  if (fstat(fd, &info) != 0 || info.st_size < kHeader + kMinBytes || read(fd, header, kHeader) != kHeader ||
      !MsuTracks_Header(header, &loop)) {
    close(fd);
    return false;
  }
  *st = (Stream){ .fd = fd, .song = song, .loops = MsuTracks_Loops(song) };
  st->bytes = (u32)(info.st_size - kHeader) / kFrameBytes * kFrameBytes;
  st->loop_byte = loop < st->bytes / kFrameBytes ? loop * kFrameBytes : 0;
  memset(g_buf, 0, sizeof(g_buf));
  for (int i = 0; i < kBlocks; i++) g_buf[i].data_vaddr = g_mem + i * kBlock;
  ndspChnReset(kChannel);
  ndspChnSetInterp(kChannel, NDSP_INTERP_LINEAR);
  ndspChnSetRate(kChannel, kRate);
  ndspChnSetFormat(kChannel, NDSP_FORMAT_STEREO_PCM16);
  g_stat_song = song;
  return true;
}

// Reads the next block and queues it. False when the card gave nothing.
static bool Feed(Stream *st) {
  ndspWaveBuf *wb = &g_buf[st->next];
  u8 *dst = (u8 *)wb->data_vaddr;
  u32 done = 0;
  while (done < kBlock && !st->ended) {
    const u32 left = st->bytes - st->pos, want = kBlock - done < left ? kBlock - done : left;
    const u64 t0 = svcGetSystemTick();
    const int got = read(st->fd, dst + done, want);
    const u64 took = svcGetSystemTick() - t0;
    if (took > g_stat_slowest) g_stat_slowest = took;
    g_stat_reads++;
    if (got <= 0) return false;
    done += (u32)got;
    st->pos += (u32)got;
    if (st->pos < st->bytes) continue;
    if (!st->loops) st->ended = true;
    else if (lseek(st->fd, (off_t)(kHeader + st->loop_byte), SEEK_SET) < 0) return false;
    else st->pos = st->loop_byte;
  }
  wb->nsamples = done / kFrameBytes;
  if (!wb->nsamples) return true;
  DSP_FlushDataCache(dst, done);
  ndspChnWaveBufAdd(kChannel, wb);
  st->next = (st->next + 1) % kBlocks;
  return true;
}

static void ReaderMain(void *arg) {
  (void)arg;
  Stream st = { .fd = -1 };
  u32 seen = 0;
  float level = -1;
  bool held = false;
  while (!g_quit) {
    LightLock_Lock(&g_lock);
    const bool changed = g_request != seen;
    const int want = g_want;
    seen = g_request;
    if (!changed && st.fd < 0) g_idle = true;
    LightLock_Unlock(&g_lock);

    if (changed) {
      Close(&st);
      if (want && !Open(&st, want)) {
        g_bad[want] = true;
        g_failed = true;
      }
      level = -1, held = false;
      continue;
    }
    if (st.fd < 0) {
      LightEvent_Wait(&g_wake);
      continue;
    }
    if (level != g_level) SetMix(level = g_level);
    if (held != g_held) ndspChnSetPaused(kChannel, held = g_held);
    const int queued = Queued();
    if (st.ended) {
      if (!queued) {
        Close(&st);
        g_finished = true;
        continue;
      }
    } else if (queued < kBlocks) {
      if (!queued && st.started) g_stat_dry++;
      if (!Feed(&st)) {   // the card is gone or the file is cut
        g_bad[st.song] = true;
        Close(&st);
        g_failed = true;
      }
      continue;
    } else {
      st.started = true;
    }
    LightEvent_WaitTimeout(&g_wake, 10000000LL);
  }
  Close(&st);
}

// ---- the main thread's side ---------------------------------------------------------------------

static void Request(int song) {
  if (song == 0 && g_want == 0) return;
  LightLock_Lock(&g_lock);
  g_want = song;
  g_request++;
  g_idle = false;
  g_finished = false;
  LightLock_Unlock(&g_lock);
  LightEvent_Signal(&g_wake);
}

// sm_rtl.h: what the sound driver plays when the game asks for `track`; 0 when the pack plays it.
static uint8 MusicHook(uint8 bank, uint8 track, bool resync) {
  const int song = MsuTracks_Song(bank, track);
  const bool have = g_on && song && g_files[song] && !g_bad[song];
  if (!resync) {
    if (!have) {
      Request(0);
      return track;
    }
    if (g_want != song || g_finished) Request(song);   // the one playing goes on, as with the driver
    return 0;
  }
  // The option changed, or a save state or a reset brought another moment of the game. A fanfare is not started
  // halfway through; the driver's song starts again if the state was saved while the pack played it.
  if (have && MsuTracks_Loops(song)) {
    if (g_want != song) Request(song);
    return 0;
  }
  if (g_want != song) Request(0);
  const bool silent = g_spc_player->port_to_snes[0] == 0;
  return song && MsuTracks_Loops(song) && silent ? track : kRtlMusicKeep;
}

static void WaitIdle(void) {
  Request(0);
  for (int i = 0; g_thread && i < 200; i++) {
    LightLock_Lock(&g_lock);
    const bool idle = g_idle;
    LightLock_Unlock(&g_lock);
    if (idle) return;
    svcSleepThread(5000000LL);
  }
}

static void ScanPack(void) {
  g_count = 0;
  for (int i = 1; i <= kMsuSongs; i++) free(g_files[i]), g_files[i] = NULL, g_bad[i] = false;
  DIR *dir = opendir(MSU_DIR);
  if (!dir) return;
  for (struct dirent *e; (e = readdir(dir)) != NULL;) {
    const int song = MsuTracks_FromFileName(e->d_name);
    if (!song || strlen(e->d_name) > 250) continue;
    // Two files with the same number (two packs in the folder): the first by name, whatever the card's order.
    if (g_files[song] && strcmp(g_files[song], e->d_name) <= 0) continue;
    g_count += !g_files[song];
    free(g_files[song]);
    g_files[song] = strdup(e->d_name);
  }
  closedir(dir);
}

static bool StartReader(void) {
  if (g_thread) return true;
  if (!g_mem) g_mem = (u8 *)linearAlloc(kBlock * kBlocks);
  if (!g_mem) return false;
  // Core 0, one step above the game: it nearly always sleeps or waits for the card. The S-DSP already takes what
  // core 1 gives an application.
  s32 prio = 0x30;
  svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
  g_quit = false;
  g_thread = threadCreate(ReaderMain, NULL, kStack, prio > 0x19 ? prio - 1 : 0x19, 0, false);
  return g_thread != NULL;
}

void MsuMusic_Set(bool on) {
  if (!g_ready) {   // no sound at all: only remember it
    g_on = on;
    return;
  }
  WaitIdle();
  g_on = false;
  if (on) {
    ScanPack();
    g_on = true;
    if (g_count && !StartReader()) {
      Debug_Log("msu: no memory or thread for the reader");
      g_count = 0;
    }
    if (!g_count) for (int i = 1; i <= kMsuSongs; i++) free(g_files[i]), g_files[i] = NULL;
    Debug_Log("msu: %d songs in " MSU_DIR "/", g_count);
  }
  g_rtl_music_resync = true;
}

void MsuMusic_Init(bool on) {
  LightLock_Init(&g_lock);
  LightEvent_Init(&g_wake, RESET_ONESHOT);
  g_ready = true;
  g_rtl_music_hook = MusicHook;
  MsuMusic_Set(on);
}

void MsuMusic_Exit(void) {
  if (!g_ready) return;
  g_ready = false;
  g_rtl_music_hook = NULL;
  if (g_thread) {
    g_quit = true;
    LightEvent_Signal(&g_wake);
    threadJoin(g_thread, U64_MAX);
    threadFree(g_thread);
    g_thread = NULL;
  }
  linearFree(g_mem);
  g_mem = NULL;
}

bool MsuMusic_On(void) { return g_on; }
int MsuMusic_SongCount(void) { return g_count; }

void MsuMusic_Frame(bool held, int volume, int music_volume) {
  if (!g_ready) return;
  g_held = held;
  const float level = kPackGain * (float)volume / 200.0f * (float)music_volume / 100.0f;
  g_level = level > 1.0f ? 1.0f : level;
  if (g_failed) {
    g_failed = false;
    Debug_Log("msu: song %d could not be played, the original's instead", g_want);
    g_want = 0;
    g_rtl_music_resync = true;
  }
}

MsuMusicStats MsuMusic_TakeStats(void) {
  const MsuMusicStats s = { g_stat_song, g_stat_reads, g_stat_dry, (float)g_stat_slowest / (float)CPU_TICKS_PER_MSEC };
  g_stat_reads = g_stat_dry = 0;
  g_stat_slowest = 0;
  return s;
}
