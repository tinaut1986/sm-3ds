// The PS Vita's backend of the GPU PPU renderer (source/gpu_ppu.h), behind the calls of the
// 3DS's (source/gpu_ppu_3ds.h), which the main loop uses on both consoles.
//
// A frame is drawn in three offscreen scenes, one texel per SNES pixel; screen pixel (x, y) is target
// pixel (x - f->x0, y - f->y0). Two sets of them: 512x272 and, for PIXEL PERFECT X1, 960x544.
//   main   the layers and sprites. Colour = the texel, alpha = colour math applies to the pixel.
//          Depth = the priority level: sprites first, last in OAM order to first with no test (so the
//          first one wins), then the layers where their level is higher.
//   sub    the same for the subscreen; alpha = there is a picture there.
//   final  each band through one program that does the SNES's sums (colour math, half, clip to
//          black, brightness) on the 5-bit values, exactly as gpu_ppu_ref.c; the colour window's
//          rectangles again over it with their own flags; then the masks and the HUD list.
// VitaGpu_DrawPicture (vita_frontend.c calls it once per shown frame) enlarges `final` onto the
// display, so a picture can be shown again without drawing it again.
#include "gpu_ppu_3ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <3ds.h>
#include <psp2/gxm.h>

#include "vita_frontend.h"
#include "vita_gxm.h"

enum { kSets = 2 };
static const struct { int w, h; } kSize[kSets] = { { 512, 272 }, { 960, 544 } };

typedef struct { float x, y, z, u, v; uint8_t c[4]; } TexVtx;
typedef struct { float x, y, u, v; uint8_t fixed[4], mode[4], op[4]; } MixVtx;   // fixed.w = brightness

// A change here means compiling the programs again on a console: platform/vita/shaders/README.md.
static const char kTexVertex[] =
    "void main(float3 aPos, float2 aUv, float4 aCol, uniform float4 uScreen,\n"
    "          out float4 oPos : POSITION, out float2 oUv : TEXCOORD0, out float4 oCol : TEXCOORD1)\n"
    "{\n"
    "    oPos = float4(aPos.x * uScreen.x + uScreen.z, aPos.y * uScreen.y + uScreen.w, aPos.z, 1.0f);\n"
    "    oUv = aUv;\n"
    "    oCol = aCol;\n"
    "}\n";
static const char kTexFragment[] =
    "float4 main(float2 vUv : TEXCOORD0, float4 vCol : TEXCOORD1, uniform sampler2D tex : TEXUNIT0) : COLOR\n"
    "{\n"
    "    float4 c = tex2D(tex, vUv);\n"
    "    if (c.a < 0.5f) discard;\n"
    "    return float4(c.rgb * vCol.rgb, vCol.a);\n"
    "}\n";
// The layers' and the sprites': the texel as it is. (half: twice as fast as float on this GPU.)
static const char kLayerFragment[] =
    "half4 main(float2 vUv : TEXCOORD0, half4 vCol : TEXCOORD1, uniform sampler2D tex : TEXUNIT0) : COLOR\n"
    "{\n"
    "    half4 c = tex2D(tex, vUv);\n"
    "    if (c.a < 0.5h) discard;\n"
    "    return half4(c.rgb, vCol.a);\n"
    "}\n";
// A flat colour.
static const char kFlatFragment[] =
    "half4 main(half4 vCol : TEXCOORD1) : COLOR\n"
    "{\n"
    "    return vCol;\n"
    "}\n";
// The same, with nothing outside the texture (mode 7's large field).
static const char kBorderFragment[] =
    "float4 main(float2 vUv : TEXCOORD0, float4 vCol : TEXCOORD1, uniform sampler2D tex : TEXUNIT0) : COLOR\n"
    "{\n"
    "    float4 c = tex2D(tex, vUv);\n"
    "    if (c.a < 0.5f || vUv.x < 0.0f || vUv.y < 0.0f || vUv.x >= 1.0f || vUv.y >= 1.0f) discard;\n"
    "    return float4(c.rgb * vCol.rgb, vCol.a);\n"
    "}\n";
static const char kMixVertex[] =
    "void main(float2 aPos, float2 aUv, float4 aFixed, float4 aMode, float4 aOp, uniform float4 uScreen,\n"
    "          out float4 oPos : POSITION, out float2 oUv : TEXCOORD0, out half4 oFixed : TEXCOORD1,\n"
    "          out half4 oMode : TEXCOORD2)\n"
    "{\n"
    "    oPos = float4(aPos.x * uScreen.x + uScreen.z, aPos.y * uScreen.y + uScreen.w, 0.5f, 1.0f);\n"
    "    oUv = aUv;\n"
    "    oFixed = half4(aFixed);\n"
    "    oMode = half4(aMode.x, aMode.y * (1.0f - 2.0f * aOp.x), aMode.z, aMode.y * aMode.w);\n"
    "}\n";
// vMode: 1 = keep the main colour (0: clipped to black); colour math, 1 adding, -1 subtracting; the subscreen; half.
// The targets' alphas are 0 or 1. Every number is a whole one that a half holds exactly, once the interpolated ones are
// rounded (a constant comes out of the interpolation a hair off).
#define MIX_FRAGMENT(result)                                                                            \
    "half4 main(float2 vUv : TEXCOORD0, half4 vFixed : TEXCOORD1, half4 vMode : TEXCOORD2,\n"           \
    "           uniform sampler2D main_tex : TEXUNIT0, uniform sampler2D sub_tex : TEXUNIT1) : COLOR\n" \
    "{\n"                                                                                               \
    "    half4 m = tex2D(main_tex, vUv);\n"                                                             \
    "    half4 s = tex2D(sub_tex, vUv);\n"                                                              \
    "    half4 fixed_c = floor(vFixed + 0.5h);\n"                                                       \
    "    half4 mode = floor(vMode + 0.5h);\n"                                                           \
    "    half from_sub = mode.z * s.a;\n"                                                               \
    "    half3 o = lerp(fixed_c.rgb, floor(s.rgb * 31.0h + 0.5h), from_sub);\n"                         \
    "    half3 c = max(floor(m.rgb * 31.0h + 0.5h) * mode.x + o * (m.a * mode.y), 0.0h);\n"             \
    "    half half_on = m.a * mode.w * (1.0h - mode.z + from_sub);\n"                                   \
    "    c = min(floor(c * (1.0h - 0.5h * half_on) + 0.01h), 31.0h);\n"                                 \
    "    c = c * 8.0h + floor(c * 0.25h);\n"                                                            \
    result                                                                                              \
    "}\n"
static const char kMixFragment[] = MIX_FRAGMENT("    return half4(c / 255.0h, 1.0h);\n");   // brightness 15: nearly always
static const char kMixFadeFragment[] =
    MIX_FRAGMENT("    return half4(floor(float3(c) * fixed_c.a / 15.0f + 0.01f) / 255.0f, 1.0h);\n");

static bool g_ready, g_failed;
typedef struct { VitaGxmTarget main, sub, final; bool sub_clear; } TargetSet;
static TargetSet g_sets[kSets], *g_set = &g_sets[0];   // the one the picture is in
static int g_tw = 512, g_th = 272;   // the size of the targets being drawn
static struct { bool on; int hud_dx, hud_dy; } g_x1;
// X1's frame: its final pass goes straight to the display (one full-screen copy less), again each time the picture is
// shown, and into the final target only for a read-back. The main loop's frame stays as it is until the next one.
static const GpuFrame *g_x1_frame;
static bool g_x1_read;   // the final target has it
static SceGxmVertexProgram *g_tex_vp, *g_mix_vp;
static SceGxmFragmentProgram *g_tex_fp, *g_layer_fp, *g_flat_fp, *g_border_fp, *g_mix_fp, *g_fade_fp;
static const SceGxmProgramParameter *g_tex_screen, *g_mix_screen;
static uint64_t g_wait_ticks, g_submit_ticks, g_copy_ticks;
static int g_copy_bytes;

// The picture in g_set->final: columns [x0, x1) and rows [y0, y1) of the screen; target pixel = (x + off_x, y + off_y).
static struct { bool have, pixel_perfect, stars; int x0, x1, y0, y1, off_x, off_y, bright; } g_pic;

// ---- Textures -------------------------------------------------------------------------------
// The renderer writes texels into a shadow in the 3DS's layout (8x8 blocks, Morton order); the blocks it
// changed go to the linear texture the GPU reads once the GPU has finished the frame before.

typedef struct {
  VitaGxmBlock mem;
  SceGxmTexture tex;
  uint16_t *px;
  int w, h;
  uint32_t *blocks;   // a bit per 8x8 block to copy
  int words;
  bool queued;
} TexImpl;

enum { kMaxDirty = 1024 };
static TexImpl *g_dirty[kMaxDirty];
static int g_dirty_n;

bool GpuBackend_TexCreate(GpuTex *t, int w, int h) {
  TexImpl *im = (TexImpl *)calloc(1, sizeof(*im));
  if (!im) return false;
  im->words = ((w >> 3) * (h >> 3) + 31) / 32;
  im->px = (uint16_t *)calloc((size_t)w * h, 2);
  im->blocks = (uint32_t *)calloc(im->words, 4);
  im->mem = VitaGxm_Alloc((size_t)w * h * 2, w * h >= 512 * 512, false, "sm_tex");
  if (!im->px || !im->blocks || !im->mem.cpu) {
    VitaGxm_Free(&im->mem);
    free(im->px);
    free(im->blocks);
    free(im);
    return false;
  }
  memset(im->mem.cpu, 0, (size_t)w * h * 2);
  sceGxmTextureInitLinear(&im->tex, im->mem.cpu, SCE_GXM_TEXTURE_FORMAT_U5U5U5U1_RGBA, w, h, 0);
  sceGxmTextureSetMinFilter(&im->tex, SCE_GXM_TEXTURE_FILTER_POINT);
  sceGxmTextureSetMagFilter(&im->tex, SCE_GXM_TEXTURE_FILTER_POINT);
  sceGxmTextureSetUAddrMode(&im->tex, SCE_GXM_TEXTURE_ADDR_REPEAT);
  sceGxmTextureSetVAddrMode(&im->tex, SCE_GXM_TEXTURE_ADDR_REPEAT);
  im->w = w, im->h = h;
  *t = (GpuTex){ .px = im->px, .w = w, .h = h, .impl = im };
  return true;
}

void GpuBackend_TexFree(GpuTex *t) {
  TexImpl *im = (TexImpl *)t->impl;
  if (im) {
    for (int i = 0; i < g_dirty_n; i++)
      if (g_dirty[i] == im) g_dirty[i--] = g_dirty[--g_dirty_n];
    VitaGxm_WaitIdle();
    VitaGxm_Free(&im->mem);
    free(im->blocks);
    free(im->px);
    free(im);
  }
  memset(t, 0, sizeof(*t));
}

static void CopyBlocks(TexImpl *im) {
  const int bw = im->w >> 3, w = im->w;
  uint16_t *const dst = (uint16_t *)im->mem.cpu;
  for (int wi = 0; wi < im->words; wi++) {
    uint32_t bits = im->blocks[wi];
    im->blocks[wi] = 0;
    while (bits) {
      const int b = wi * 32 + __builtin_ctz(bits);
      bits &= bits - 1;
      // Morton order inside the block: a row's texels are in pairs at +0, +4, +16 and +20.
      static const uint8_t kRow[8] = { 0, 2, 8, 10, 32, 34, 40, 42 };
      const uint16_t *src = im->px + b * 64;
      uint16_t *d = dst + (b / bw) * 8 * w + (b % bw) * 8;
      for (int y = 0; y < 8; y++, d += w) {
        const uint16_t *s = src + kRow[y];
        uint16_t row[8];
        memcpy(row, s, 4);
        memcpy(row + 2, s + 4, 4);
        memcpy(row + 4, s + 16, 4);
        memcpy(row + 6, s + 20, 4);
        memcpy(d, row, 16);
      }
      g_copy_bytes += 128;
    }
  }
  im->queued = false;
}

static void Queue(TexImpl *im) {
  if (im->queued) return;
  if (g_dirty_n == kMaxDirty) {   // not reachable with the renderer's few dozen textures
    VitaGxm_WaitIdle();
    CopyBlocks(im);
    return;
  }
  im->queued = true;
  g_dirty[g_dirty_n++] = im;
}

void GpuBackend_TexBlockWritten(GpuTex *t, int block) {
  TexImpl *im = (TexImpl *)t->impl;
  if (!im || block < 0 || block >= (t->w >> 3) * (t->h >> 3)) return;
  im->blocks[block >> 5] |= 1u << (block & 31);
  Queue(im);
}

void GpuBackend_TexWritten(GpuTex *t, int y0, int y1) {
  TexImpl *im = (TexImpl *)t->impl;
  if (y0 < 0) y0 = 0;
  if (y1 > t->h) y1 = t->h;
  if (!im || y1 <= y0) return;
  const int bw = t->w >> 3;
  for (int b = (y0 >> 3) * bw; b < ((y1 + 7) >> 3) * bw; b++) im->blocks[b >> 5] |= 1u << (b & 31);
  Queue(im);
}

void GpuBackend_BeforeTexWrite(void) {}   // the texels go to the shadow

static void FlushTextures(void) {
  g_copy_bytes = 0;
  g_wait_ticks = g_copy_ticks = 0;
  if (!g_dirty_n) return;
  const u64 t0 = svcGetSystemTick();
  VitaGxm_WaitIdle();
  const u64 t1 = svcGetSystemTick();
  for (int i = 0; i < g_dirty_n; i++) CopyBlocks(g_dirty[i]);
  g_dirty_n = 0;
  g_wait_ticks = t1 - t0;
  g_copy_ticks = svcGetSystemTick() - t1;
}

// ---- Programs -------------------------------------------------------------------------------

typedef struct { const char *name; SceGxmAttributeFormat format; int count, offset; } Attr;

static SceGxmProgram *VertexProgram(const char *name, const char *src, const Attr *attrs, int n, int stride,
                                    SceGxmVertexProgram **out, const SceGxmProgramParameter **screen) {
  SceGxmProgram *gxp = VitaGxm_LoadProgram(name, src, false);
  SceGxmShaderPatcherId id;
  if (!gxp || sceGxmShaderPatcherRegisterProgram(VitaGxm_Patcher(), gxp, &id) < 0) return NULL;
  SceGxmVertexAttribute va[8];
  for (int i = 0; i < n; i++) {
    const SceGxmProgramParameter *p = sceGxmProgramFindParameterByName(gxp, attrs[i].name);
    if (!p) return NULL;
    va[i] = (SceGxmVertexAttribute){ 0, (unsigned short)attrs[i].offset, (unsigned char)attrs[i].format,
                                     (unsigned char)attrs[i].count,
                                     (unsigned short)sceGxmProgramParameterGetResourceIndex(p) };
  }
  const SceGxmVertexStream stream = { (unsigned short)stride, SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
  *screen = sceGxmProgramFindParameterByName(gxp, "uScreen");
  if (!*screen || sceGxmShaderPatcherCreateVertexProgram(VitaGxm_Patcher(), id, va, n, &stream, 1, out) < 0) return NULL;
  return gxp;
}

static bool FragmentProgram(const char *name, const char *src, const SceGxmProgram *vertex, SceGxmFragmentProgram **out) {
  SceGxmProgram *gxp = VitaGxm_LoadProgram(name, src, true);
  SceGxmShaderPatcherId id;
  return gxp && sceGxmShaderPatcherRegisterProgram(VitaGxm_Patcher(), gxp, &id) >= 0 &&
         sceGxmShaderPatcherCreateFragmentProgram(VitaGxm_Patcher(), id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                  SCE_GXM_MULTISAMPLE_NONE, NULL, vertex, out) >= 0;
}

static bool MakePrograms(void) {
  static const Attr kTexAttrs[] = {
    { "aPos", SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, offsetof(TexVtx, x) },
    { "aUv", SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, offsetof(TexVtx, u) },
    { "aCol", SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4, offsetof(TexVtx, c) },
  };
  static const Attr kMixAttrs[] = {
    { "aPos", SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, offsetof(MixVtx, x) },
    { "aUv", SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, offsetof(MixVtx, u) },
    { "aFixed", SCE_GXM_ATTRIBUTE_FORMAT_U8, 4, offsetof(MixVtx, fixed) },
    { "aMode", SCE_GXM_ATTRIBUTE_FORMAT_U8, 4, offsetof(MixVtx, mode) },
    { "aOp", SCE_GXM_ATTRIBUTE_FORMAT_U8, 4, offsetof(MixVtx, op) },
  };
  const SceGxmProgram *tex = VertexProgram("sm_tex_v.cg", kTexVertex, kTexAttrs, 3, sizeof(TexVtx), &g_tex_vp, &g_tex_screen);
  const SceGxmProgram *mix = VertexProgram("sm_mix_v.cg", kMixVertex, kMixAttrs, 5, sizeof(MixVtx), &g_mix_vp, &g_mix_screen);
  return tex && mix && FragmentProgram("sm_tex_f.cg", kTexFragment, tex, &g_tex_fp) &&
         FragmentProgram("sm_border_f.cg", kBorderFragment, tex, &g_border_fp) &&
         FragmentProgram("sm_layer_f.cg", kLayerFragment, tex, &g_layer_fp) &&
         FragmentProgram("sm_flat_f.cg", kFlatFragment, tex, &g_flat_fp) &&
         FragmentProgram("sm_mix_f.cg", kMixFragment, mix, &g_mix_fp) &&
         FragmentProgram("sm_fade_f.cg", kMixFadeFragment, mix, &g_fade_fp);
}

bool GpuPpu3ds_Init(void) {
  if (g_ready || g_failed) return g_ready;
  g_ready = VitaGxm_Init();
  for (int i = 0; i < kSets && g_ready; i++) {
    TargetSet *s = &g_sets[i];
    const int w = kSize[i].w, h = kSize[i].h;
    g_ready = VitaGxm_TargetCreate(&s->main, w, h, false, "sm_main") && VitaGxm_TargetCreate(&s->sub, w, h, false, "sm_sub") &&
              VitaGxm_TargetCreate(&s->final, w, h, false, "sm_final") && VitaGxm_TargetAddDepth(&s->main, "sm_main_depth") &&
              VitaGxm_TargetAddDepth(&s->sub, "sm_sub_depth");
  }
  g_ready = g_ready && MakePrograms();
  g_failed = !g_ready;
  if (g_failed) fprintf(stderr, "gpu_ppu_vita: could not start\n");
  return g_ready;
}
bool GpuPpu3ds_Ready(void) { return g_ready; }
void GpuPpu3ds_Exit(void) {
  if (VitaGxm_Ready()) VitaGxm_WaitIdle();
  g_ready = false;
}

// ---- Drawing --------------------------------------------------------------------------------

static TexVtx *g_vtx;   // the run being built, in the frame's arena
static int g_quads, g_cap;

static void SetScreen(const SceGxmProgramParameter *param) {
  const float screen[4] = { 2.0f / (float)g_tw, -2.0f / (float)g_th, -1.0f, 1.0f };
  void *buf = NULL;
  sceGxmReserveVertexDefaultUniformBuffer(VitaGxm_Context(), &buf);
  sceGxmSetUniformDataF(buf, param, 0, 4, screen);
}

static void Begin(int max_quads) {
  g_vtx = (TexVtx *)VitaGxm_FrameAlloc((size_t)max_quads * 4 * sizeof(TexVtx), 16);
  g_quads = 0;
  g_cap = g_vtx ? max_quads : 0;
}

static void Draw(const SceGxmTexture *tex, SceGxmFragmentProgram *fp) {
  if (!g_quads) return;
  SceGxmContext *ctx = VitaGxm_Context();
  sceGxmSetFragmentProgram(ctx, fp);
  sceGxmSetFragmentTexture(ctx, 0, tex);
  sceGxmSetVertexStream(ctx, 0, g_vtx);
  sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, VitaGxm_QuadIndices(), (unsigned)g_quads * 6);
  g_vtx += g_quads * 4;
  g_cap -= g_quads;
  g_quads = 0;
}

// Corners: top-left, bottom-left, bottom-right, top-right.
static void Push(float x0, float y0, float x1, float y1, float z, const float u[4], const float v[4], uint32_t rgba) {
  if (g_quads >= g_cap) return;
  TexVtx *q = g_vtx + g_quads++ * 4;
  const float xs[4] = { x0, x0, x1, x1 }, ys[4] = { y0, y1, y1, y0 };
  for (int k = 0; k < 4; k++) {
    TexVtx vtx = { xs[k], ys[k], z, u[k], v[k], { 0 } };
    memcpy(vtx.c, &rgba, 4);
    q[k] = vtx;
  }
}

static inline float LevelZ(int level) { return 1.0f - (float)(level + 1) / 17.0f; }

// Rows [y0, y1) of a quad that is not mode 7.
static void PushPlain(const GpuFrame *f, const GpuQuad *qd, int y0, int y1, float z, uint32_t rgba) {
  const GpuTex *t = f->tex[qd->tex];
  const float tw = 1.0f / (float)t->w, th = 1.0f / (float)t->h;
  float u0 = (float)qd->sx * tw, u1 = (float)(qd->sx + qd->w) * tw;
  float v0 = (float)qd->sy * th, v1 = (float)(qd->sy + qd->h) * th;
  if (qd->flags & kGpuQuadFlipX) { const float s = u0; u0 = u1, u1 = s; }
  if (qd->flags & kGpuQuadFlipY) { const float s = v0; v0 = v1, v1 = s; }
  const float per_row = (v1 - v0) / (float)qd->h;
  v1 = v0 + per_row * (float)(y1 - qd->y);
  v0 += per_row * (float)(y0 - qd->y);
  const float u[4] = { u0, u0, u1, u1 }, v[4] = { v0, v1, v1, v0 };
  Push((float)(qd->x + g_pic.off_x), (float)(y0 + g_pic.off_y), (float)(qd->x + qd->w + g_pic.off_x), (float)(y1 + g_pic.off_y), z, u, v, rgba);
}

// Mode 7: see PushAffine in gpu_ppu_3ds.c (the half steps and the bias).
static void PushAffine(const GpuQuad *qd, float z, uint32_t rgba) {
  enum { kPlane = 1024 * 256 };
  const double bias = ((qd->ax | qd->ay | qd->adx | qd->ady | qd->ardx | qd->ardy) & 63) == 0 ? 32.0 : 0.5;
  double px = qd->ax, py = qd->ay;
  if (!(qd->flags & kGpuQuadBorder)) {
    px = (double)((uint32_t)qd->ax % kPlane);
    py = (double)((uint32_t)qd->ay % kPlane);
  }
  float u[4], v[4];
  for (int k = 0; k < 4; k++) {
    const double i = k >= 2 ? qd->w - 0.5 : -0.5, r = k == 1 || k == 2 ? qd->h - 0.5 : -0.5;
    u[k] = (float)((px + qd->adx * i + qd->ardx * r + bias) / kPlane);
    v[k] = (float)((py + qd->ady * i + qd->ardy * r + bias) / kPlane);
  }
  Push((float)(qd->x + g_pic.off_x), (float)(qd->y + g_pic.off_y), (float)(qd->x + qd->w + g_pic.off_x),
       (float)(qd->y + qd->h + g_pic.off_y), z, u, v, rgba);
}

static const SceGxmTexture *TexOf(const GpuFrame *f, int tex) { return &((TexImpl *)f->tex[tex]->impl)->tex; }

// The main screen's quads (or the subscreen's) of every band into the scene that is open.
static void DrawLayers(const GpuFrame *f, bool sub) {
  SceGxmContext *ctx = VitaGxm_Context();
  sceGxmSetVertexProgram(ctx, g_tex_vp);
  SetScreen(g_tex_screen);
  sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
  Begin(f->quad_count + f->band_count + 1);

  // What is behind everything: the backdrop, or nothing (alpha 0) on the subscreen.
  static const float kMid[4] = { 0.5f, 0.5f, 0.5f, 0.5f };
  for (int i = 0; i < f->band_count; i++) {
    const GpuBand *b = &f->bands[i];
    if (b->black) continue;
    uint32_t c = 0;
    if (!sub) {
      const uint32_t r = b->backdrop & 31, g = (b->backdrop >> 5) & 31, bl = (b->backdrop >> 10) & 31;
      c = (r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (bl << 3 | bl >> 2) << 16 | (b->backdrop_math ? 0xFF000000u : 0);
    }
    Push(0, (float)(b->y0 + g_pic.off_y), (float)g_tw, (float)(b->y1 + g_pic.off_y), 1.0f, kMid, kMid, c);
  }
  Draw(VitaGxm_WhiteTexture(), g_flat_fp);

  // The sprites come first in each band's list. Bands never share a row, so all of them can go in one run.
  static uint16_t next[kGpuMaxQuads];
  int16_t head[kGpuMaxTex][2], tail[kGpuMaxTex][2];   // the other quads by texture; [1]: with a border
  memset(head, -1, sizeof(head));
  static uint16_t group[kGpuMaxTex * 2];   // texture * 2 + border, in the order of their first quads
  int groups = 0;
  int run_tex = -1;
  for (int i = 0; i < f->band_count; i++) {
    const GpuBand *b = &f->bands[i];
    if (b->black) continue;
    const int first = sub ? b->sub_first : b->main_first, count = sub ? b->sub_count : b->main_count;
    for (int q = first + count - 1; q >= first; q--) {
      const GpuQuad *qd = &f->quads[q];
      if (!(qd->flags & kGpuQuadObj)) continue;
      if (qd->tex != run_tex) {
        if (run_tex >= 0) Draw(TexOf(f, run_tex), g_layer_fp);
        run_tex = qd->tex;
      }
      PushPlain(f, qd, qd->y, qd->y + qd->h, LevelZ(qd->level), 0x00FFFFFFu | (sub || (qd->flags & kGpuQuadMath) ? 0xFF000000u : 0));
    }
    for (int q = first; q < first + count; q++) {
      const GpuQuad *qd = &f->quads[q];
      if (qd->flags & kGpuQuadObj) continue;
      const int k = (qd->flags & kGpuQuadBorder) != 0;
      if (head[qd->tex][k] < 0) head[qd->tex][k] = (int16_t)q, group[groups++] = (uint16_t)(qd->tex * 2 + k);
      else next[tail[qd->tex][k]] = (uint16_t)q;
      tail[qd->tex][k] = (int16_t)q;
      next[q] = 0xFFFF;
    }
  }
  if (run_tex >= 0) Draw(TexOf(f, run_tex), g_layer_fp);

  // The layers, a texture at a time. Two quads of the same level never overlap except within a texture or between
  // mode 7's (the plane and the cells sent to other stereo planes: Ceres' shaft), where the first in the list wins.
  sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_LESS);
  for (int i = 0; i < groups; i++) {
    const int t = group[i] / 2, k = group[i] & 1;
    for (unsigned q = (unsigned)head[t][k]; q != 0xFFFF; q = next[q]) {
      const GpuQuad *qd = &f->quads[q];
      const uint32_t c = 0x00FFFFFFu | (sub || (qd->flags & kGpuQuadMath) ? 0xFF000000u : 0);
      if (qd->flags & kGpuQuadAffine) PushAffine(qd, LevelZ(qd->level), c);
      else PushPlain(f, qd, qd->y, qd->y + qd->h, LevelZ(qd->level), c);
    }
    Draw(TexOf(f, t), k ? g_border_fp : g_layer_fp);
  }
}

// A rectangle of band `b` through the mix program, with its flags changed by `clip` and `no_math`; one quad for
// each run of rows with the same fixed colour.
static int PushMix(MixVtx *out, int cap, const GpuFrame *f, const GpuBand *b, int x0, int y0, int x1, int y1, bool clip, bool no_math) {
  int n = 0;
  if (y0 < b->y0) y0 = b->y0;
  if (y1 > b->y1) y1 = b->y1;
  for (int y = y0; y < y1 && x1 > x0;) {
    const uint16_t fixed = b->black ? 0 : GpuBandFixed(f, b, y);
    int end = y + 1;
    while (end < y1 && (b->black || GpuBandFixed(f, b, end) == fixed)) end++;
    if (n == cap) return n;
    MixVtx *q = out + n++ * 4;
    for (int k = 0; k < 4; k++) {
      const float x = (float)((k >= 2 ? x1 : x0) + g_pic.off_x), yy = (float)((k == 1 || k == 2 ? end : y) + g_pic.off_y);
      const MixVtx v = {
        x, yy, x / (float)g_tw, yy / (float)g_th,
        { fixed & 31, (fixed >> 5) & 31, (fixed >> 10) & 31, b->black ? 0 : b->brightness },
        { !(b->clip || clip), b->math && !no_math, b->add_subscreen, b->half },
        { b->subtract },
      };
      q[k] = v;
    }
    y = end;
  }
  return n;
}

// The menus' stars in the margins, where the game's starfield would repeat (see DrawMenuStars in gpu_ppu_3ds.c).
// Called with the texel program set.
static void DrawMenuStars(const GpuFrame *f) {
  enum { kCount = 30, kDots = 5 };
  static const uint32_t kDot[kDots] = { 0xDE6BDE, 0x940084, 0xBD00B5, 0xBDB5A5, 0x7B3121 };   // 0xBBGGRR
  static const uint32_t kGlow[4] = { 0xDE6BDE, 0x940084, 0x5A0042, 0x390018 };                 // centre out
  static const float kMid[4] = { 0.5f, 0.5f, 0.5f, 0.5f };
  const int left = -f->x0, right = f->x1 - 256, bright = f->bands[0].black ? 0 : f->bands[0].brightness;
  if (left < 16 || right < 16) return;
  Begin(2 * kCount * 16);
  uint32_t s = 0x5eed1234u;
  for (int side = 0; side < 2; side++)
    for (int i = 0; i < kCount; i++) {
      s = s * 1664525u + 1013904223u;
      const int x = (side ? 256 : f->x0) + (int)((s >> 8) % (uint32_t)(side ? right : left)) + g_pic.off_x;
      const int y = (int)((s >> 16) % 224u) + g_pic.off_y;
      s = s * 1664525u + 1013904223u;
      const bool diamond = i < 3;
      for (int r = diamond ? 3 : 0; r >= 0; r--) {   // the outer steps first
        const uint32_t c = diamond ? kGlow[r] : kDot[(s >> 12) % kDots];
        const uint32_t k = (c & 255) * bright / 15 | ((c >> 8 & 255) * bright / 15) << 8 | ((c >> 16) * bright / 15) << 16;
        for (int dy = -r; dy <= r; dy++) {
          const int w = r - (dy < 0 ? -dy : dy);
          Push((float)(x - w), (float)(y + dy), (float)(x + w + 1), (float)(y + dy + 1), 0.5f, kMid, kMid, k | 0xFF000000u);
        }
      }
    }
  Draw(VitaGxm_WhiteTexture(), g_tex_fp);
}

// The HUD list, in order, each row at its band's brightness.
static void DrawHud(const GpuFrame *f) {
  Begin(f->hud_count * f->band_count);
  int run_tex = -1;
  for (int i = 0; i < f->band_count; i++) {
    const GpuBand *b = &f->bands[i];
    if (b->black) continue;
    const uint32_t k = (uint32_t)b->brightness * 17;
    for (int q = f->hud_first; q < f->hud_first + f->hud_count; q++) {
      const GpuQuad *qd = &f->quads[q];
      const int y0 = qd->y > b->y0 ? qd->y : b->y0, y1 = qd->y + qd->h < b->y1 ? qd->y + qd->h : b->y1;
      if (y1 <= y0) continue;
      if (qd->tex != run_tex) {
        if (run_tex >= 0) Draw(TexOf(f, run_tex), g_tex_fp);
        run_tex = qd->tex;
      }
      PushPlain(f, qd, y0, y1, 0.5f, k | k << 8 | k << 16 | 0xFF000000u);
    }
  }
  if (run_tex >= 0) Draw(TexOf(f, run_tex), g_tex_fp);
}

// X1's HUD on its own, see-through where it has nothing, in the small set's final target. Target pixels are X2's.
static void DrawHudPicture(const GpuFrame *f) {
  static const float kMid[4] = { 0.5f, 0.5f, 0.5f, 0.5f };
  const int off_x = g_pic.off_x, off_y = g_pic.off_y;
  g_tw = kSize[0].w, g_th = kSize[0].h;
  g_pic.off_x = g_x1.hud_dx, g_pic.off_y = g_x1.hud_dy;
  VitaGxm_BeginTargetScene(&g_sets[0].final);
  sceGxmSetVertexProgram(VitaGxm_Context(), g_tex_vp);
  SetScreen(g_tex_screen);
  Begin(1);
  Push(0, 0, (float)g_tw, (float)g_th, 0.5f, kMid, kMid, 0);
  Draw(VitaGxm_WhiteTexture(), g_tex_fp);
  DrawHud(f);
  VitaGxm_EndScene();
  g_pic.off_x = off_x, g_pic.off_y = off_y;
}

static int Faded(const GpuBand *b) { return b->black || b->brightness != 15; }

// The finished picture into the open scene (the set's final target, or X1's display) from the main and sub ones.
static void DrawFinal(const GpuFrame *f) {
  SceGxmContext *ctx = VitaGxm_Context();
  const int cap = f->band_count + f->cw_count * 2 + 2 * (kGpuRows + 2 * kGpuMaxExtraRows) + 64;
  MixVtx *mix = (MixVtx *)VitaGxm_FrameAlloc((size_t)cap * 4 * sizeof(MixVtx), 16);
  // The bands at full brightness, then the others (bands never share a row).
  int n = 0, full = 0;
  for (int fade = 0; mix && fade < 2; fade++) {
    for (int i = 0; i < f->band_count; i++)
      if (Faded(&f->bands[i]) == fade)
        n += PushMix(mix + n * 4, cap - n, f, &f->bands[i], f->x0, f->bands[i].y0, f->x1, f->bands[i].y1, false, false);
    for (int i = 0; i < f->band_count; i++) {
      const GpuBand *b = &f->bands[i];
      if (Faded(b) != fade) continue;
      for (int c = b->cw_first; c < b->cw_first + b->cw_count && !b->black; c++) {
        const GpuCwRect *r = &f->cw[c];
        const int x0 = r->x < f->x0 ? f->x0 : r->x, x1 = r->x + r->w > f->x1 ? f->x1 : r->x + r->w;
        n += PushMix(mix + n * 4, cap - n, f, b, x0, r->y, x1, r->y + r->h, r->clip, r->no_math);
      }
    }
    if (!fade) full = n;
  }
  if (n) {
    sceGxmSetVertexProgram(ctx, g_mix_vp);
    SetScreen(g_mix_screen);
    sceGxmSetFragmentTexture(ctx, 0, &g_set->main.tex);
    sceGxmSetFragmentTexture(ctx, 1, &g_set->sub.tex);
    for (int fade = 0; fade < 2; fade++) {
      const int first = fade ? full : 0, count = fade ? n - full : full;
      if (!count) continue;
      sceGxmSetFragmentProgram(ctx, fade ? g_fade_fp : g_mix_fp);
      sceGxmSetVertexStream(ctx, 0, mix + first * 4);
      sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, VitaGxm_QuadIndices(), (unsigned)count * 6);
    }
  }

  sceGxmSetVertexProgram(ctx, g_tex_vp);
  SetScreen(g_tex_screen);
  if (g_pic.stars && f->band_count > 0) DrawMenuStars(f);
  Begin(f->mask_count + 1);
  static const float kMid[4] = { 0.5f, 0.5f, 0.5f, 0.5f };
  for (int i = 0; i < f->mask_count; i++) {
    const GpuMaskRect *m = &f->mask[i];
    Push((float)(m->x + g_pic.off_x), (float)(m->y + g_pic.off_y), (float)(m->x + m->w + g_pic.off_x), (float)(m->y + m->h + g_pic.off_y),
         0.5f, kMid, kMid, 0xFF000000u);
  }
  Draw(VitaGxm_WhiteTexture(), g_tex_fp);
  if (!g_x1.on) {
    DrawHud(f);
  } else if (f->hud_count) {   // X1: twice as large, from the small set's picture (DrawHudPicture)
    static const float u[4] = { 0, 0, 1, 1 }, v[4] = { 0, 1, 1, 0 };
    Begin(1);
    Push(0, 0, (float)(2 * kSize[0].w), (float)(2 * kSize[0].h), 0.5f, u, v, 0xFFFFFFFFu);
    Draw(&g_sets[0].final.tex, g_tex_fp);
  }
}

void GpuPpu3ds_DrawAndPresent(const GpuFrame *f, bool pixel_perfect, float slider, bool gameplay, StereoScreen screen) {
  (void)slider, (void)gameplay, (void)screen;
  if (!g_ready) return;
  FlushTextures();
  const u64 t0 = svcGetSystemTick();
  g_pic.have = true;
  g_pic.pixel_perfect = pixel_perfect;
  g_set = &g_sets[g_x1.on];
  g_pic.off_x = -f->x0, g_pic.off_y = -f->y0;
  g_pic.x0 = f->show_x0, g_pic.x1 = f->show_x1, g_pic.y0 = f->y0, g_pic.y1 = f->y1;
  bool any_sub = false;
  for (int i = 0; i < f->band_count; i++) any_sub |= f->bands[i].add_subscreen && f->bands[i].sub_count;
  if (g_x1.on && f->hud_count) DrawHudPicture(f);
  g_tw = g_set->main.width, g_th = g_set->main.height;
  VitaGxm_BeginTargetScene(&g_set->main);
  DrawLayers(f, false);
  VitaGxm_EndScene();
  if (any_sub || !g_set->sub_clear) {   // left empty when no band uses it
    VitaGxm_BeginTargetScene(&g_set->sub);
    DrawLayers(f, true);
    VitaGxm_EndScene();
    g_set->sub_clear = !any_sub;
  }
  g_x1_frame = g_x1.on ? f : NULL, g_x1_read = false;
  if (!g_x1.on) {
    VitaGxm_BeginTargetScene(&g_set->final);
    DrawFinal(f);
    VitaGxm_EndScene();
  }
  g_submit_ticks = svcGetSystemTick() - t0;
}

// A frame the CPU renderer drew: 256x224 pixels 0x00RRGGBB, 256 a row.
void VitaGpu_SoftPicture(const uint32_t *px, bool pixel_perfect) {
  if (!GpuPpu3ds_Init()) return;
  g_pic.have = true, g_pic.pixel_perfect = pixel_perfect, g_pic.off_x = g_pic.off_y = 0;
  g_set = &g_sets[0], g_x1.on = false, g_x1_frame = NULL;
  g_pic.x0 = 0, g_pic.x1 = 256, g_pic.y0 = 0, g_pic.y1 = 224;
  uint32_t *copy = (uint32_t *)VitaGxm_FrameAlloc(256 * 224 * 4, 16);
  SceGxmTexture *tex = (SceGxmTexture *)VitaGxm_FrameAlloc(sizeof(*tex), 16);
  if (!copy || !tex) return;
  memcpy(copy, px, 256 * 224 * 4);
  sceGxmTextureInitLinear(tex, copy, SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1RGB, 256, 224, 0);
  VitaGxm_BeginTargetScene(&g_set->final);
  VitaGxmState s = VitaGxm_PlainState(tex);
  s.alphaRef = 0;
  VitaGxm_SetState(&s);
  VitaGxm_Rect(0, 0, 256, 224, 0, 0, 1, 1);
  VitaGxm_EndScene();
}

// ---- The display ----------------------------------------------------------------------------

static VitaGxmScaled g_scaled;
static float g_scale;

void VitaGpu_SetX1(bool on, int hud_dx, int hud_dy) { g_x1.on = on, g_x1.hud_dx = hud_dx, g_x1.hud_dy = hud_dy; }

// Before the display scene: the enlarged copy the SHARP filter needs.
void VitaGpu_PreparePicture(void) {
  if (!g_pic.have || g_x1_frame) return;
  const int w = g_pic.x1 - g_pic.x0, h = g_pic.y1 - g_pic.y0;
  g_scale = g_set == &g_sets[1] ? 1.0f : g_pic.pixel_perfect ? 2.0f : (float)VITA_GXM_DISPLAY_H / (float)h;
  g_scaled = VitaGxm_PrepareScaled(&g_set->final.tex, g_set->final.width, g_set->final.height,
                                   (float)(g_pic.x0 + g_pic.off_x), (float)(g_pic.y0 + g_pic.off_y),
                                   (float)w, (float)h, g_scale, VITA_GXM_SCALE_SHARP);
}

// Inside the display scene: black, and the picture centred on it.
void VitaGpu_DrawPicture(void) {
  static const float kBlack[4] = { 0, 0, 0, 1 };
  if (g_x1_frame) {   // as large as the display: nothing around it
    DrawFinal(g_x1_frame);
    return;
  }
  VitaGxm_FillRect(0, 0, VITA_GXM_DISPLAY_W, VITA_GXM_DISPLAY_H, kBlack);
  if (!g_pic.have) return;
  const float w = (float)(g_pic.x1 - g_pic.x0) * g_scale, h = (float)(g_pic.y1 - g_pic.y0) * g_scale;
  VitaGxmState s = VitaGxm_PlainState(g_scaled.tex);
  s.alphaRef = 0;
  VitaGxm_SetState(&s);
  const float x = (float)(int)((VITA_GXM_DISPLAY_W - w) * 0.5f), y = (float)(int)((VITA_GXM_DISPLAY_H - h) * 0.5f);
  VitaGxm_Rect(x, y, w, h, g_scaled.u0, g_scaled.v0, g_scaled.u1, g_scaled.v1);
}

void GpuPpu3ds_WaitIdle(void) { if (VitaGxm_Ready()) VitaGxm_WaitIdle(); }

// The port's own text over the picture (column-major RGBA8, as on the 3DS): vita_frontend.c draws it.
void GpuPpu3ds_SetOverlay(const uint32_t *px, int corner) { VitaFront_SetPanel(kPanelFps, px, 64, 64, 64, 64, corner); }
void GpuPpu3ds_SetToast(const uint32_t *px) { VitaFront_SetPanel(kPanelToast, px, 512, 64, 300, 36, 0); }
void GpuPpu3ds_SetPrompt(const uint32_t *px, int w, int h) { VitaFront_SetPanel(kPanelPrompt, px, kGpuPromptW, kGpuPromptH, w, h, 0); }
void GpuPpu3ds_SetMenuStars(bool on) { g_pic.stars = on; }

// ---- Reading back, and the debug calls --------------------------------------------------------

void GpuPpu3ds_LastTimes(float *wait_ms, float *submit_ms) {
  *wait_ms = (float)g_wait_ticks / 1000.0f;
  *submit_ms = (float)(g_submit_ticks + g_copy_ticks) / 1000.0f;
}
void GpuPpu3ds_SetPlaneTint(int mode) { (void)mode; }
void GpuPpu3ds_SetForceTwoEyes(bool on) { (void)on; }
void GpuPpu3ds_SetGpuTest(int mode) { (void)mode; }
int GpuPpu3ds_LastEyes(void) { return 1; }
void GpuPpu3ds_LastSubmitParts(float *tex_ms, float *eyes_ms, float *end_ms) {
  *tex_ms = (float)g_copy_ticks / 1000.0f;
  *eyes_ms = (float)g_submit_ticks / 1000.0f;
  *end_ms = 0;
}
void GpuPpu3ds_LastTexStats(float *copy_ms, float *flush_ms, int *runs, int *kb) {
  *copy_ms = (float)g_copy_ticks / 1000.0f;
  *flush_ms = 0, *runs = 0, *kb = g_copy_bytes >> 10;
}
void GpuPpu3ds_LastGpuTimes(float *draw_ms, float *proc_ms, float *cmdbuf) { *draw_ms = *proc_ms = *cmdbuf = 0; }
const char *GpuPpu3ds_CalibrationText(void) { return g_ready ? "SceGxm" : "not started"; }

// The picture's pixel at screen (x, y), 0x00BBGGRR; black outside it. The scene must be finished.
static inline uint32_t PicturePixel(int x, int y) {
  if (x < g_pic.x0 || x >= g_pic.x1 || y < g_pic.y0 || y >= g_pic.y1) return 0;
  return ((const uint32_t *)g_set->final.mem.cpu)[(y + g_pic.off_y) * g_set->final.width + x + g_pic.off_x] & 0xFFFFFF;
}

static bool FinishPicture(void) {
  if (!g_ready || !g_pic.have) return false;
  if (g_x1_frame && !g_x1_read) {
    VitaGxm_BeginTargetScene(&g_set->final);
    DrawFinal(g_x1_frame);
    VitaGxm_EndScene();
    g_x1_read = true;
  }
  sceGxmFinish(VitaGxm_Context());   // also the scenes of a frame not shown yet
  return true;
}

bool GpuPpu3ds_ReadBack(uint8_t *out, int pitch) {
  if (!FinishPicture()) return false;
  for (int y = 0; y < 224; y++)
    for (int x = 0; x < 256; x++) ((uint32_t *)(out + y * pitch))[x] = __builtin_bswap32(PicturePixel(x, y)) >> 8;
  return true;
}

const uint32_t *GpuPpu3ds_ReadTop(void) {
  static uint32_t top[400 * 240];
  if (!FinishPicture()) return NULL;
  for (int x = 0; x < 400; x++)
    for (int y = 0; y < 240; y++) top[x * 240 + 239 - y] = __builtin_bswap32(PicturePixel(x - 72, y - 8)) | 0xFF;
  return top;
}
const uint32_t *GpuPpu3ds_ReadTopRight(void) { return NULL; }
