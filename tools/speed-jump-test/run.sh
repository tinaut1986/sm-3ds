#!/bin/bash
# Host check of the Speed Booster jump with HEAVY PHYSICS, tools/speed-jump-test/speed_jump_test.c.
# Usage: tools/speed-jump-test/run.sh /path/to/rom.sfc
# Boots the game headless and warps into the Post Crocomire Jump Room (AB8F) with the items a player has
# there and the corridor's power bomb blocks gone. Samus runs left with the Speed Booster and jumps off
# the ramp at every timing; the leap must reach the left door (the way to the Grapple Beam) with the
# original physics and with HEAVY PHYSICS. Before the fix, HEAVY PHYSICS never reached it: its gravity
# took most of the Speed Booster's extra height and air time (sm/src/sm_90.c, Samus_AddRunSpeedToJump and
# the hang at the top in Samus_DetermineAccel_Y).
set -e
ROM=$(realpath "$1")
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
WORK=${WORK:-/tmp/sm-speed-jump-test}
mkdir -p "$WORK/saves"
S=$ROOT/sm
SRCS=$(ls $S/src/*.c $S/src/snes/*.c | grep -v "/main.c\|opengl.c\|glsl_shader.c")
gcc -O2 -fno-strict-aliasing -I"$S" -I"$ROOT/source" -I"$ROOT/third_party/sdl_keys" \
    -DSYSTEM_VOLUME_MIXER_AVAILABLE=0 -DFULL_NATIVE -DSM_WARP_DEBUG -w $SRCS "$ROOT/source/sm_map.c" "$ROOT/source/sm_warp.c" \
    "$ROOT/tools/speed-jump-test/speed_jump_test.c" -o "$WORK/speed_jump_test" -lm
cd "$WORK" && ./speed_jump_test "$ROM" 2>&1 | grep -v "^Warning\|Unable\|v1=\|\*\*\* \|arrival:"
