# The PS Vita version

The same game and port as the 3DS's (`source/`, `sm/`), built for the PS Vita over a small layer that stands in for
libctru. Title ID `SMTV00001`; its files are in `ux0:data/supermetroid/`, where the player puts the ROM (any `.sfc` or
`.smc` with the right sha1) and where saves, `config.ini`, save states and `debug/` go.

## Build

On Linux or WSL with [VitaSDK](https://vitasdk.org), from this folder:

```sh
make -j4 DEBUG_TOOLS=1 VERSION=v1.0.15-dev.1     # -> build/sm-vita.vpk
make -j4 BUILD=~/sm-vita-build ...               # objects elsewhere: much faster when the repository is on /mnt
```

Without `VERSION` it comes from git as on the 3DS. Changing `CFLAGS` needs a `make clean`.
`python install.py <ip> --vpk build/sm-vita.vpk --launch` installs it on a console that runs VSA.

## What is where

| File | What it is |
|---|---|
| `include/3ds.h`, `source/ctru_vita.c`, `ndsp_vita.c`, `httpc_vita.c` | the part of libctru the port uses: threads, locks, time, sound channels (mixed here), HTTP (libcurl) |
| `source/vita_gxm.c` | the screen, memory, scenes and shader programs (from `../mzm`) |
| `source/gpu_ppu_vita.c` | the GPU backend of `source/gpu_ppu.c`: main screen, subscreen, then the colour math in one pass |
| `source/vita_frontend.c` | buttons, the menu (the 3DS's bottom screen, over the game) by touch and by buttons, the keyboard |
| `source/update_install.c`, `helper/`, `pkg/` | the updater's install: a helper app (`SMTU00001`) replaces the game while it is closed |
| `source/link_vita.c` | remote control of DEBUG_TOOLS builds (`docs/debug-tools.md`) |
| `source/system_vita.c` | what the Vita has no use for (CIA, 3dsx, DSP firmware) |
| `shaders/` | the shader programs, compiled (its README) |
| `sce_sys/`, `make-livearea.py` | icon and LiveArea |

## Controls

Circle, Cross, Triangle and Square are the SNES's A, B, X and Y by position. The left stick moves like the D-pad. A tap on the
bottom right corner of the screen opens and closes the menu. In it, the D-pad moves, Circle taps, Cross goes back, L and R
change tab.

## Things to know

- **No automatic NEON** (`-fno-tree-vectorize`): the game reads 16-bit words at odd addresses, and the vector loads GCC
  makes of those loops crash there.
- **Mode 7's textures keep the order of the list** (`DrawLayers`): several share a priority level in Ceres' shaft.
- Tile decoding is never put off to the next frame, as the 3DS does under load: every frame is the CPU renderer's picture.
- PIXEL PERFECT fills the screen at X2 (480x272 of the room) or X1 (960x544, its HUD at X2); X3 would need 672 rows. X1 and
  X2 show more room than the SNES's tilemaps hold: the blocks come from maps of their own (`GPU_BIG_VIEW`,
  `GpuPpu_SetBigMap`). The title and the menus stay at X2, and so does the SNES's own view (VIEW: ORIGINAL).
- X1's shaders work in half precision and its last pass draws straight into the display: with full precision and a copy it
  ran at 45 fps.
- The system does not let a running app replace itself, and uninstalling the helper in the run it has just opened sends
  the player to the home screen, so the next run does it.
