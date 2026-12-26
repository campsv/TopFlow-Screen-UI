#!/bin/bash
# Build the host simulator (sim.c) on the libraries build_preview.sh made.
# system()/popen() are replaced, so device commands are only logged, never run.
# usage: bash tests/ui/build_sim.sh PORT [extra gcc flags]
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; PORT="${1:-29463}"; shift || true
CACHE="${DEVUI_PREVIEW_CACHE:-$HOME/.cache/devui-preview}"; FT="$CACHE/src/freetype"; LH="$CACHE/src/litehtml"
O="$(mktemp -d)"; trap 'rm -rf "$O"' EXIT
F="-g -O1 -w -DDEVUI_SIM -D_GNU_SOURCE -Dsystem=sim_system -Dpopen=sim_popen -Dtouch_input_init=touch_input_init_real -DDEVUI_BACKEND_PORT=$PORT -DDEVUI_LINK_PORT=$((PORT+1)) -I$ROOT -I$ROOT/include -I$ROOT/third_party/stb -I$FT/include -pthread $*"
for f in data json touch_input devui_ext livewp selfcheck qr pinyin oper island plana linkd; do gcc -std=c11 $F -c "$ROOT/src/$f.c" -o "$O/$f.o"; done
gcc -std=c11 $F -Utouch_input_init -c "$ROOT/tests/ui/sim.c" -o "$O/sim.o"
cat > "$O/cmd.c" <<'C'
#include <stdio.h>
#include <stdlib.h>
static void lg(const char *c) { const char *p = getenv("SIM_CMD_LOG"); FILE *f = p ? fopen(p, "a") : NULL; if (f) { fprintf(f, "%s\n", c); fclose(f); } }
int sim_system(const char *c) { lg(c); return 0; }
FILE *sim_popen(const char *c, const char *m) { (void)c; return popen("true", m); }
C
gcc -c "$O/cmd.c" -o "$O/cmd.o"
g++ -std=c++17 -g -O1 -w -I"$ROOT/include" -I"$FT/include" -I"$LH/include" -I"$LH/include/litehtml" -I"$ROOT/third_party/stb" $* -c "$ROOT/src/html_view.cpp" -o "$O/html_view.o"
g++ $* "$O"/*.o "$CACHE/liblitehtml.a" "$CACHE/libfreetype.a" -pthread -lm -o "$CACHE/sim"
echo "SIM-BUILT $CACHE/sim"
