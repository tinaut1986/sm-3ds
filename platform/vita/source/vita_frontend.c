// The PS Vita's screen and controls (vita_frontend.h), behind the hid and gfx calls of source/main.c.
//
// Buttons: by position, as on the 3DS (Circle = A, Cross = B, Triangle = X, Square = Y); the left stick is
// the circle pad. The 3DS's bottom screen (source/bottom_ui.c, 320x240) is a menu over the game at twice
// its size: a tap in the bottom-right corner of the screen opens it and the game waits meanwhile. It works
// by touch, or by buttons: the d-pad moves the focus from box to box, the accept button (the system's
// choice) taps it, the left stick drags (the map, a list), L and R change tab, the other button goes back
// or closes it, START closes it. A tap outside it closes it too.
#include "vita_frontend.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <3ds.h>
#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/ctrl.h>
#include <psp2/ime_dialog.h>
#include <psp2/system_param.h>
#include <psp2/touch.h>

#include "bottom_ui.h"
#include "gpu_ppu_3ds.h"
#include "ui_draw.h"
#include "updater.h"
#include "vita_gxm.h"

enum {
  kMenuScale = 2, kMenuW = 320 * kMenuScale, kMenuH = 240 * kMenuScale,
  kMenuX = (VITA_GXM_DISPLAY_W - kMenuW) / 2, kMenuY = (VITA_GXM_DISPLAY_H - kMenuH) / 2,
  kCorner = 96,   // the corner that opens it, in screen pixels
};

static SceCtrlData g_pad;
static unsigned g_accept = SCE_CTRL_CIRCLE, g_back = SCE_CTRL_CROSS;
static bool g_menu;
static u32 g_held, g_down, g_up;      // for the game, in the 3DS's bits
static unsigned g_menu_prev;          // the pad's buttons of the last poll
static unsigned g_swallowed;          // held when the menu closed: kept from the game until released
static bool g_finger, g_finger_ignored;
static touchPosition g_touch;         // what the shared frontend reads

// ---- The boxes of the menu, for the buttons ---------------------------------------------------

enum { kMaxBoxes = 128 };
static Rect g_box[kMaxBoxes];
static int g_boxes;
static int g_focus_x = 160, g_focus_y = 60;   // the centre of the focused box
static bool g_focus_shown;                    // hidden while the finger is used

void VitaNav_Begin(void) { g_boxes = 0; }

void VitaNav_Box(int x, int y, int w, int h) {
  if (y < 24 || w < 8 || h < 8 || y + h > 240 || g_boxes == kMaxBoxes) return;   // the tabs are L and R's
  for (int i = 0; i < g_boxes; i++)
    if (g_box[i].x == x && g_box[i].y == y && g_box[i].w == w && g_box[i].h == h) return;
  g_box[g_boxes++] = (Rect){ x, y, w, h };
}

static int FocusedBox(void) {
  int best = -1, best_d = 1 << 30;
  for (int i = 0; i < g_boxes; i++) {
    const int dx = g_box[i].x + g_box[i].w / 2 - g_focus_x, dy = g_box[i].y + g_box[i].h / 2 - g_focus_y;
    const int d = dx * dx + dy * dy * 4;
    if (d < best_d) best = i, best_d = d;
  }
  return best;
}

static bool MoveFocus(int dx, int dy) {
  const int cur = FocusedBox();
  if (cur < 0) return false;
  const int cx = g_box[cur].x + g_box[cur].w / 2, cy = g_box[cur].y + g_box[cur].h / 2;
  int best = -1, best_d = 1 << 30;
  for (int i = 0; i < g_boxes; i++) {
    const int x = g_box[i].x + g_box[i].w / 2 - cx, y = g_box[i].y + g_box[i].h / 2 - cy;
    const int along = x * dx + y * dy, across = dx ? (y < 0 ? -y : y) : (x < 0 ? -x : x);
    if (i == cur || along < 4) continue;
    const int d = along + across * 3;
    if (d < best_d) best = i, best_d = d;
  }
  if (best < 0) return false;
  g_focus_x = g_box[best].x + g_box[best].w / 2;
  g_focus_y = g_box[best].y + g_box[best].h / 2;
  return true;
}

// ---- Input ------------------------------------------------------------------------------------

static void CloseMenu(void) {
  g_menu = false;
  g_swallowed = g_pad.buttons;
}

static void OpenMenu(void) {
  g_menu = true;
  g_focus_shown = true;
  BottomUi_Refresh();
}

bool VitaFront_MenuOpen(void) { return g_menu; }

static int Stick(int v) { return v > 128 + 48 || v < 128 - 48 ? v - 128 : 0; }

// The menu by buttons: a virtual finger on the focused box or dragged by the stick.
static void MenuButtons(void) {
  static int repeat, scroll;       // frames until a held direction moves again; frames left of a scroll step
  static int scroll_dir;
  static bool dragging;
  static float drag_x, drag_y;
  const unsigned b = g_pad.buttons, fresh = b & ~g_menu_prev;

  if (fresh & SCE_CTRL_START) { CloseMenu(); return; }
  if (fresh & g_back) {
    if (!BottomUi_NavBack()) CloseMenu();
    return;
  }
  if (fresh & SCE_CTRL_LTRIGGER) BottomUi_NavTab(-1);
  if (fresh & SCE_CTRL_RTRIGGER) BottomUi_NavTab(+1);

  const int sx = Stick(g_pad.lx), sy = Stick(g_pad.ly);
  if (sx || sy) {
    if (!dragging) dragging = true, drag_x = 160, drag_y = 130;
    else drag_x -= (float)sx * 0.04f, drag_y -= (float)sy * 0.04f;
    // At an edge the finger lifts and comes back to the middle.
    if (drag_x < 8 || drag_x > 311 || drag_y < 40 || drag_y > 231) dragging = false;
    else g_touch = (touchPosition){ (u16)drag_x, (u16)drag_y };
    return;
  }
  dragging = false;
  if (scroll > 0) {   // a step of a list: the finger drags it, and lifts on the last frame
    g_touch = (touchPosition){ 160, (u16)(130 - scroll_dir * (8 - scroll) * 5) };
    if (--scroll == 0) g_touch = (touchPosition){ 0, 0 };
    return;
  }

  const int dx = (b & SCE_CTRL_RIGHT ? 1 : 0) - (b & SCE_CTRL_LEFT ? 1 : 0);
  const int dy = dx ? 0 : (b & SCE_CTRL_DOWN ? 1 : 0) - (b & SCE_CTRL_UP ? 1 : 0);
  if (dx || dy) {
    if (fresh & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_DOWN | SCE_CTRL_UP)) repeat = 0;
    if (repeat <= 0) {
      if (!g_focus_shown) g_focus_shown = true;
      else if (dx && BottomUi_NavSlider(g_focus_x, g_focus_y, dx)) {}
      else if (!MoveFocus(dx, dy) && dy) scroll = 8, scroll_dir = dy;
      repeat = repeat < 0 ? 6 : 18;
    } else if (--repeat == 0) {
      repeat = -1;
    }
  } else {
    repeat = 0;
  }
  if (b & g_accept) {
    const int f = FocusedBox();
    g_focus_shown = true;
    // A volume bar is moved with left and right: a tap would set it to where the finger falls.
    if (f >= 0 && !BottomUi_NavSlider(g_focus_x, g_focus_y, 0)) g_touch = (touchPosition){ (u16)(g_box[f].x + g_box[f].w / 2), (u16)(g_box[f].y + g_box[f].h / 2) };
  }
}

// The front panel: 1920x1088 for the 960x544 screen.
static void PollTouch(void) {
  SceTouchData t;
  const bool down = sceTouchPeek(SCE_TOUCH_PORT_FRONT, &t, 1) >= 0 && t.reportNum > 0;
  const int x = down ? t.report[0].x / 2 : 0, y = down ? t.report[0].y / 2 : 0;
  const bool inside = x >= kMenuX && x < kMenuX + kMenuW && y >= kMenuY && y < kMenuY + kMenuH;
  if (down && !g_finger) {
    g_finger_ignored = !g_menu || !inside;
    if (!g_menu) {
      if (x >= VITA_GXM_DISPLAY_W - kCorner && y >= VITA_GXM_DISPLAY_H - kCorner) OpenMenu();
    } else if (!inside) {
      CloseMenu();
    }
    g_focus_shown = false;
  }
  g_finger = down;
  if (down && !g_finger_ignored && g_menu) {
    int px = (x - kMenuX) / kMenuScale, py = (y - kMenuY) / kMenuScale;
    px = px < 1 ? 1 : px > 319 ? 319 : px;
    py = py < 1 ? 1 : py > 239 ? 239 : py;
    g_touch = (touchPosition){ (u16)px, (u16)py };
  }
}

void hidScanInput(void) {
  static const struct { unsigned vita; u32 ctr; } kMap[] = {
    { SCE_CTRL_CIRCLE, KEY_A }, { SCE_CTRL_CROSS, KEY_B }, { SCE_CTRL_TRIANGLE, KEY_X }, { SCE_CTRL_SQUARE, KEY_Y },
    { SCE_CTRL_LTRIGGER, KEY_L }, { SCE_CTRL_RTRIGGER, KEY_R }, { SCE_CTRL_START, KEY_START }, { SCE_CTRL_SELECT, KEY_SELECT },
    { SCE_CTRL_UP, KEY_DUP }, { SCE_CTRL_DOWN, KEY_DDOWN }, { SCE_CTRL_LEFT, KEY_DLEFT }, { SCE_CTRL_RIGHT, KEY_DRIGHT },
  };
  if (sceCtrlPeekBufferPositive(0, &g_pad, 1) < 0) return;
  g_touch = (touchPosition){ 0, 0 };
  {   // the updater's questions are asked in the menu: it opens once for each
    static UpdPrompt seen = UPD_PROMPT_NONE;
    const UpdPrompt prompt = Updater_Prompt();
    if (prompt != seen && prompt != UPD_PROMPT_NONE && !g_menu) OpenMenu();
    seen = prompt;
  }
  const bool was_open = g_menu;
  // A row of the CONTROLS window waiting for its new button: the press is for the shared frontend.
  const bool capturing = g_menu && BottomUi_CapturingButton();
  PollTouch();
  if (g_menu && was_open && !capturing) MenuButtons();
  g_menu_prev = g_pad.buttons;
  g_swallowed &= g_pad.buttons;
  u32 held = 0;
  if (!g_menu || capturing)
    for (size_t i = 0; i < sizeof(kMap) / sizeof(kMap[0]); i++)
      if (g_pad.buttons & ~g_swallowed & kMap[i].vita) held |= kMap[i].ctr;
  if (capturing) g_swallowed |= g_pad.buttons;   // not also a press for the menu or the game
  g_down = held & ~g_held;
  g_up = g_held & ~held;
  g_held = held;
}
u32 hidKeysDown(void) { return g_down; }
u32 hidKeysUp(void) { return g_up; }
u32 hidKeysHeld(void) { return g_held; }
void hidTouchRead(touchPosition *pos) { *pos = g_touch; }
void hidCircleRead(circlePosition *pos) {   // ±155, up positive
  *pos = (circlePosition){ 0, 0 };
  if (!g_menu) *pos = (circlePosition){ (s16)((g_pad.lx - 128) * 155 / 128), (s16)((128 - g_pad.ly) * 155 / 128) };
}

// ---- The screen -------------------------------------------------------------------------------

static struct { const uint32_t *px; int tex_w, tex_h, w, h, corner; } g_panel[kPanelCount];

void VitaFront_SetPanel(int panel, const uint32_t *px, int tex_w, int tex_h, int w, int h, int corner) {
  g_panel[panel].px = px;
  if (!px) return;
  g_panel[panel].tex_w = tex_w, g_panel[panel].tex_h = tex_h;
  g_panel[panel].w = w, g_panel[panel].h = h, g_panel[panel].corner = corner;
}

// A w x h box from the top-left corner of a column-major picture (source/ui_draw.h), at twice its size. The
// picture goes to the GPU as it is: a texture of tex_h x tex_w texels, drawn turned.
static void DrawColumnMajor(const uint32_t *px, int tex_w, int tex_h, int w, int h, float x, float y, bool blend) {
  const size_t bytes = (size_t)tex_h * w * 4;
  void *copy = VitaGxm_FrameAlloc(bytes, 16);
  SceGxmTexture *tex = (SceGxmTexture *)VitaGxm_FrameAlloc(sizeof(*tex), 16);
  (void)tex_w;
  if (!copy || !tex) return;
  memcpy(copy, px, bytes);
  sceGxmTextureInitLinear(tex, copy, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_RGBA, tex_h, w, 0);
  sceGxmTextureSetMinFilter(tex, SCE_GXM_TEXTURE_FILTER_POINT);
  sceGxmTextureSetMagFilter(tex, SCE_GXM_TEXTURE_FILTER_POINT);
  VitaGxmState s = VitaGxm_PlainState(tex);
  s.alphaRef = 0;
  s.blend = blend ? VITA_GXM_BLEND_ALPHA : VITA_GXM_BLEND_OPAQUE;
  VitaGxm_SetState(&s);
  const float x1 = x + (float)(w * 2), y1 = y + (float)(h * 2), low = (float)(tex_h - h) / (float)tex_h;
  const float xs[4] = { x, x, x1, x1 }, ys[4] = { y, y1, y1, y };
  const float us[4] = { 1, low, low, 1 }, vs[4] = { 0, 0, 1, 1 };
  VitaGxm_Quad(xs, ys, us, vs);
}

static void DrawFrame(float x, float y, float w, float h, float k, const float rgba[4]) {
  VitaGxm_FillRect(x, y, w, k, rgba);
  VitaGxm_FillRect(x, y + h - k, w, k, rgba);
  VitaGxm_FillRect(x, y, k, h, rgba);
  VitaGxm_FillRect(x + w - k, y, k, h, rgba);
}

static void DrawMenu(void) {
  static const float kDim[4] = { 0, 0, 0, 0.6f }, kFocus[4] = { 1, 0.85f, 0.2f, 1 };
  VitaGxm_FillRect(0, 0, VITA_GXM_DISPLAY_W, VITA_GXM_DISPLAY_H, kDim);
  DrawColumnMajor(UiDraw_Screen(GFX_BOTTOM).px, 320, 240, 320, 240, kMenuX, kMenuY, false);
  const int f = g_focus_shown ? FocusedBox() : -1;
  if (f >= 0) {
    const Rect r = g_box[f];
    DrawFrame((float)(kMenuX + r.x * 2 - 4), (float)(kMenuY + r.y * 2 - 4), (float)(r.w * 2 + 8), (float)(r.h * 2 + 8), 4, kFocus);
  }
}

static void DrawPanels(void) {
  enum { kSW = VITA_GXM_DISPLAY_W, kSH = VITA_GXM_DISPLAY_H };
  for (int i = 0; i < kPanelCount; i++) {
    if (!g_panel[i].px) continue;
    const int w = g_panel[i].w * 2, h = g_panel[i].h * 2, corner = g_panel[i].corner;
    int x = (kSW - w) / 2, y = 8;
    if (i == kPanelFps) x = corner == 2 || corner == 4 ? kSW - w : 0, y = corner >= 3 ? kSH - h : 0;
    if (i == kPanelPrompt) y = kSH - 12 - h;
    DrawColumnMajor(g_panel[i].px, g_panel[i].tex_w, g_panel[i].tex_h, g_panel[i].w, g_panel[i].h, (float)x, (float)y, i != kPanelToast);
  }
}

void VitaFront_Present(void) {
  if (!VitaGxm_Ready()) {
    gspWaitForVBlank();
    return;
  }
  VitaGpu_PreparePicture();
  VitaGxm_BeginDisplayScene();
  VitaGxm_ClipNone();
  VitaGpu_DrawPicture();
  if (g_menu) DrawMenu();
  DrawPanels();
  VitaGxm_EndDisplay();
}

// The shared code swaps the bottom screen by itself to show its "please wait" box at once.
void gfxSwapBuffers(void) { VitaFront_Present(); }
void gfxScreenSwapBuffers(gfxScreen_t screen, bool stereo) {
  (void)screen, (void)stereo;
  if (g_menu) VitaFront_Present();
}

bool VitaFront_Init(void) {
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
  u8 language;
  CFGU_GetSystemLanguage(&language);   // starts sceAppUtil
  int button = SCE_SYSTEM_PARAM_ENTER_BUTTON_CIRCLE;
  sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, &button);
  if (button == SCE_SYSTEM_PARAM_ENTER_BUTTON_CROSS) g_accept = SCE_CTRL_CROSS, g_back = SCE_CTRL_CIRCLE;
  return GpuPpu3ds_Init();
}

void VitaFront_MessageScreen(const char *const *lines, int count) {
  Surface s = UiDraw_Screen(GFX_BOTTOM);
  UiFillRect(s, 0, 0, s.w, s.h, COL_BG);
  for (int i = 0; i < count; i++) UiDrawText(s, 6, 20 + i * 11, 1, i ? COL_TEXT : COL_TITLE, lines[i]);
  for (;;) {
    hidScanInput();
    if (g_pad.buttons & SCE_CTRL_START) return;
    g_menu = true;
    VitaNav_Begin();
    VitaFront_Present();
  }
}

// ---- The system keyboard ------------------------------------------------------------------------

static void Utf8To16(const char *in, SceWChar16 *out, size_t cap) {
  size_t n = 0;
  const unsigned char *s = (const unsigned char *)in;
  while (*s && n + 1 < cap) {
    unsigned code = *s++;
    if (code >= 0xE0 && s[0] && s[1]) code = (code & 0x0F) << 12 | (s[0] & 0x3F) << 6 | (s[1] & 0x3F), s += 2;
    else if (code >= 0xC0 && s[0]) code = (code & 0x1F) << 6 | (s[0] & 0x3F), s += 1;
    out[n++] = (SceWChar16)code;
  }
  out[n] = 0;
}

static void Utf16To8(const SceWChar16 *in, char *out, size_t cap) {
  size_t n = 0;
  for (; *in && n + 4 < cap; in++) {
    const unsigned c = *in;
    if (c < 0x80) {
      out[n++] = (char)c;
    } else if (c < 0x800) {
      out[n++] = (char)(0xC0 | c >> 6), out[n++] = (char)(0x80 | (c & 0x3F));
    } else {
      out[n++] = (char)(0xE0 | c >> 12), out[n++] = (char)(0x80 | (c >> 6 & 0x3F)), out[n++] = (char)(0x80 | (c & 0x3F));
    }
  }
  out[n] = 0;
}

void swkbdInit(SwkbdState *kb, SwkbdType type, int buttons, int max_len) {
  (void)type, (void)buttons, (void)max_len;
  memset(kb, 0, sizeof(*kb));
}
void swkbdSetHintText(SwkbdState *kb, const char *text) { snprintf(kb->hint, sizeof(kb->hint), "%s", text); }
void swkbdSetInitialText(SwkbdState *kb, const char *text) { snprintf(kb->initial, sizeof(kb->initial), "%s", text); }
void swkbdSetPasswordMode(SwkbdState *kb, int mode) { kb->password = mode != 0; }

SwkbdButton swkbdInputText(SwkbdState *kb, char *buf, size_t size) {
  static SceWChar16 title[SCE_IME_DIALOG_MAX_TITLE_LENGTH], initial[128], text[129];
  SceCommonDialogConfigParam config;
  SceImeDialogParam param;
  Utf8To16(kb->hint, title, sizeof(title) / sizeof(title[0]));
  Utf8To16(kb->initial, initial, sizeof(initial) / sizeof(initial[0]));
  memset(text, 0, sizeof(text));
  sceCommonDialogConfigParamInit(&config);
  sceCommonDialogSetConfigParam(&config);
  sceImeDialogParamInit(&param);
  param.supportedLanguages = SCE_IME_LANGUAGE_ENGLISH;
  param.languagesForced = SCE_TRUE;
  param.type = SCE_IME_TYPE_BASIC_LATIN;
  param.option = SCE_IME_OPTION_NO_AUTO_CAPITALIZATION | SCE_IME_OPTION_NO_ASSISTANCE;
  param.dialogMode = SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
  param.textBoxMode = kb->password ? SCE_IME_DIALOG_TEXTBOX_MODE_PASSWORD : SCE_IME_DIALOG_TEXTBOX_MODE_WITH_CLEAR;
  param.title = title;
  param.maxTextLength = (SceUInt32)(size - 1 < 128 ? size - 1 : 128);
  param.initialText = initial;
  param.inputTextBuffer = text;
  const int rc = sceImeDialogInit(&param);
  if (rc < 0) {
    fprintf(stderr, "sceImeDialogInit: %08x\n", rc);
    return SWKBD_BUTTON_NONE;
  }
  VitaGxm_SetCommonDialog(true);
  for (;;) {
    const SceCommonDialogStatus status = sceImeDialogGetStatus();
    if (status == SCE_COMMON_DIALOG_STATUS_FINISHED || status == SCE_COMMON_DIALOG_STATUS_NONE) break;
    VitaFront_Present();
  }
  VitaGxm_SetCommonDialog(false);
  SceImeDialogResult result;
  memset(&result, 0, sizeof(result));
  sceImeDialogGetResult(&result);
  const bool ok = result.button == SCE_IME_DIALOG_BUTTON_ENTER;
  if (ok) Utf16To8(text, buf, size);
  sceImeDialogTerm();
  memset(text, 0, sizeof(text));   // it held the password
  // What closed the dialog is not for the menu.
  if (sceCtrlPeekBufferPositive(0, &g_pad, 1) >= 0) g_menu_prev = g_pad.buttons;
  g_finger = g_finger_ignored = true;
  return ok ? SWKBD_BUTTON_CONFIRM : SWKBD_BUTTON_LEFT;
}
