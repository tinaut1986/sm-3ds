# The Vita's shader programs

The drawing's Cg programs are written in the source (`source/gpu_ppu_vita.c`, `source/vita_gxm.c`). The Vita can
compile them only with `ur0:data/libshacccg.suprx`, which many players do not have, so the VPK carries them compiled:
`app0:shaders/<hash>.gxp`, where `<hash>` comes from the program's text (`SourceHash`). The game loads the shipped
program first, then its own cache in `ux0:data/supermetroid/shaders/`, and only then tries to compile.

Changing a program's text changes its hash. Then:

1. Install a build with the new text on a Vita that has `libshacccg.suprx`.
2. Launch the game once. `ux0:data/supermetroid/sm-log.txt` says `<name> compiled -> <hash>.gxp` for each new program.
3. Copy the new `.gxp` files here, delete the ones they replace, and commit both.

The Makefile packs every `.gxp` of this folder into the VPK.
