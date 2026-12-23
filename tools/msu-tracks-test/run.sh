#!/bin/bash
# Host test of the MSU-1 packs' song numbers, file names and header (source/msu_tracks.c, P4.27).
# No ROM needed. Usage: tools/msu-tracks-test/run.sh
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
WORK=${WORK:-/tmp/sm-msu-tracks-test}
mkdir -p "$WORK"
gcc -O1 -g -Wall -Wextra -I"$ROOT/source" "$ROOT/source/msu_tracks.c" "$ROOT/tools/msu-tracks-test/msu_tracks_test.c" \
    -o "$WORK/msu_tracks_test"
"$WORK/msu_tracks_test"
