// The NDSP calls the frontend and the MSU-1 player use, on the PS Vita: a few stereo s16
// channels with a queue of wave buffers each, resampled (linear, as they ask) and mixed at
// 48 kHz by a thread that feeds sceAudioOut.
#include <3ds.h>

#include <stdio.h>
#include <string.h>

#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>

enum { kChannels = 4, kOutRate = 48000, kGrain = 512 };

typedef struct {
  ndspWaveBuf *head, *tail;
  uint64_t pos;      // in the head buffer, 32.32 samples
  uint64_t step;
  float vol[2];
  bool paused;
  int16_t last[2];   // the last sample of the buffer before, to interpolate across the join
} Channel;

static Channel g_ch[kChannels];
static LightLock g_lock;
static Thread g_thread;
static volatile bool g_quit;
static int g_port = -1;
static ndspCallback g_callback;
static void *g_callback_arg;

// Adds `n` output frames of channel `c` to `acc`.
static void MixChannel(Channel *c, int32_t *acc, int n) {
  const int vl = (int)(c->vol[0] * 4096.0f), vr = (int)(c->vol[1] * 4096.0f);
  for (int i = 0; i < n; i++) {
    while (c->head && (uint32_t)(c->pos >> 32) >= c->head->nsamples) {
      ndspWaveBuf *done = c->head;
      if (done->nsamples) memcpy(c->last, (const int16_t *)done->data_vaddr + (done->nsamples - 1) * 2, 4);
      c->pos -= (uint64_t)done->nsamples << 32;
      c->head = done->next;
      if (!c->head) c->tail = NULL, c->pos = 0;
      done->status = NDSP_WBUF_DONE;
    }
    ndspWaveBuf *b = c->head;
    if (!b) return;
    b->status = NDSP_WBUF_PLAYING;
    const uint32_t k = (uint32_t)(c->pos >> 32);
    const int f = (int)((uint32_t)c->pos >> 17);   // 15 bits
    const int16_t *s1 = (const int16_t *)b->data_vaddr + k * 2, *s0 = k ? s1 - 2 : c->last;
    const int l = s0[0] + (((s1[0] - s0[0]) * f) >> 15), r = s0[1] + (((s1[1] - s0[1]) * f) >> 15);
    acc[i * 2] += (l * vl) >> 12;
    acc[i * 2 + 1] += (r * vr) >> 12;
    c->pos += c->step;
  }
}

static void MixerMain(void *arg) {
  (void)arg;
  static int16_t out[2][kGrain * 2] __attribute__((aligned(64)));
  static int32_t acc[kGrain * 2];
  int which = 0;
  while (!g_quit) {
    memset(acc, 0, sizeof(acc));
    LightLock_Lock(&g_lock);
    for (int c = 0; c < kChannels; c++)
      if (!g_ch[c].paused && g_ch[c].head) MixChannel(&g_ch[c], acc, kGrain);
    const ndspCallback cb = g_callback;
    void *const cb_arg = g_callback_arg;
    LightLock_Unlock(&g_lock);
    if (cb) cb(cb_arg);
    int16_t *dst = out[which];
    for (int i = 0; i < kGrain * 2; i++) dst[i] = (int16_t)(acc[i] > 32767 ? 32767 : acc[i] < -32768 ? -32768 : acc[i]);
    sceAudioOutOutput(g_port, dst);   // waits until the one before has been taken
    which ^= 1;
  }
}

Result ndspInit(void) {
  LightLock_Init(&g_lock);
  for (int c = 0; c < kChannels; c++) ndspChnReset(c);
  g_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, kGrain, kOutRate, SCE_AUDIO_OUT_MODE_STEREO);
  if (g_port < 0) {
    fprintf(stderr, "sceAudioOutOpenPort: %08x\n", g_port);
    return g_port;
  }
  g_quit = false;
  g_thread = threadCreate(MixerMain, NULL, 64 * 1024, 0x18, 1, false);
  if (!g_thread) {
    sceAudioOutReleasePort(g_port);
    return -1;
  }
  return 0;
}

void ndspExit(void) {
  if (!g_thread) return;
  g_quit = true;
  threadJoin(g_thread, U64_MAX);
  threadFree(g_thread);
  g_thread = NULL;
  sceAudioOutReleasePort(g_port);
}

void ndspSetCallback(ndspCallback cb, void *arg) {
  LightLock_Lock(&g_lock);
  g_callback = cb, g_callback_arg = arg;
  LightLock_Unlock(&g_lock);
}

void ndspChnReset(int ch) {
  ndspChnWaveBufClear(ch);
  LightLock_Lock(&g_lock);
  g_ch[ch] = (Channel){ .step = (uint64_t)1 << 32, .vol = { 1.0f, 1.0f } };
  LightLock_Unlock(&g_lock);
}

void ndspChnSetRate(int ch, float rate) {
  LightLock_Lock(&g_lock);
  g_ch[ch].step = (uint64_t)((double)rate / kOutRate * 4294967296.0);
  LightLock_Unlock(&g_lock);
}

void ndspChnSetMix(int ch, float mix[12]) {
  LightLock_Lock(&g_lock);
  g_ch[ch].vol[0] = mix[0], g_ch[ch].vol[1] = mix[1];
  LightLock_Unlock(&g_lock);
}

void ndspChnSetPaused(int ch, bool paused) { g_ch[ch].paused = paused; }

void ndspChnWaveBufAdd(int ch, ndspWaveBuf *buf) {
  LightLock_Lock(&g_lock);
  Channel *c = &g_ch[ch];
  buf->next = NULL;
  buf->status = NDSP_WBUF_QUEUED;
  if (c->tail) c->tail->next = buf;
  else c->head = buf, c->pos = 0;
  c->tail = buf;
  LightLock_Unlock(&g_lock);
}

void ndspChnWaveBufClear(int ch) {
  LightLock_Lock(&g_lock);
  Channel *c = &g_ch[ch];
  for (ndspWaveBuf *b = c->head; b; b = b->next) b->status = NDSP_WBUF_DONE;
  c->head = c->tail = NULL;
  c->pos = 0;
  c->last[0] = c->last[1] = 0;
  LightLock_Unlock(&g_lock);
}
