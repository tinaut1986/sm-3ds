// The PS Vita's screen and controls around the shared frontend (source/main.c): see vita_frontend.c.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// The GPU, the buttons and the touch panel. False (logged) when the GPU did not start.
bool VitaFront_Init(void);
// Shows a frame: the game's last picture, the port's texts over it and the open menu. Waits for the display.
void VitaFront_Present(void);
// The menu (the 3DS's bottom screen) is open: the game waits under it.
bool VitaFront_MenuOpen(void);
// Lines of text on a black screen until START (the ROM is missing).
void VitaFront_MessageScreen(const char *const *lines, int count);

// The port's own texts over the game: column-major RGBA8 pictures `tex_w` x `tex_h` with a `w` x `h` box
// in the top-left corner; `px` NULL hides it, and it must live until the next call. `corner` as
// GpuPpu3ds_SetOverlay's (the FPS box only).
enum { kPanelFps, kPanelToast, kPanelPrompt, kPanelCount };
void VitaFront_SetPanel(int panel, const uint32_t *px, int tex_w, int tex_h, int w, int h, int corner);

// The menu by buttons. ui_draw.c reports the boxes it draws, bottom_ui.c when it starts a screen or a
// window over it (the boxes before are then out of reach).
void VitaNav_Begin(void);
void VitaNav_Box(int x, int y, int w, int h);

// gpu_ppu_vita.c: a picture the CPU renderer drew, and the game's picture on the display.
void VitaGpu_SoftPicture(const uint32_t *px, bool pixel_perfect);
// PIXEL PERFECT X1, for the next frame: a pixel of the game is one of the screen, and the HUD list is drawn twice as
// large, its pixel (x, y) at screen pixel (2 * (x + hud_dx), 2 * (y + hud_dy)).
void VitaGpu_SetX1(bool on, int hud_dx, int hud_dy);
void VitaGpu_PreparePicture(void);
void VitaGpu_DrawPicture(void);
