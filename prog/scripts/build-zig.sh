#!/bin/bash
# Cross-compile zwrt-devui for the device (aarch64, static musl) with zig.
# usage: ZIG="python -m ziglang" CACHE=dir-with-src/freetype,src/litehtml bash scripts/build-zig.sh OUT_DIR
# The sources in CACHE are the ones tests/ui/build_preview.sh checked out (the
# revisions in scripts/deps-revs.sh, litehtml.patch applied).
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; OUT="${1:?OUT_DIR}"; FT="$CACHE/src/freetype"; LH="$CACHE/src/litehtml"
. "$ROOT/scripts/deps-revs.sh"
[ "$(git -C "$FT" rev-parse HEAD)" = "$FREETYPE_REV" ] && [ "$(git -C "$LH" rev-parse HEAD)" = "$LITEHTML_REV" ] || { echo "wrong library revisions"; exit 1; }
T="-target aarch64-linux-musl"
CC="$ZIG cc $T"; CXX="$ZIG c++ $T"; B="$OUT/obj"; rm -rf "$B"; mkdir -p "$B"
cp "$CACHE/ft-build/ftmodule_min.h" "$B/"
GI="-I$LH/src/gumbo/include -I$LH/src/gumbo/include/gumbo"
S="-ffunction-sections -fdata-sections"
run() { "$@" & while [ "$(jobs -r | wc -l)" -ge "$(nproc)" ]; do wait -n; done; }
for s in base/ftbase base/ftsystem base/ftinit base/ftdebug base/ftbbox base/ftbitmap base/ftglyph base/ftmm cache/ftcache autofit/autofit \
         truetype/truetype cff/cff psaux/psaux psnames/psnames pshinter/pshinter sfnt/sfnt smooth/smooth gzip/ftgzip; do
    run $CC -O2 $S -w -DFT2_BUILD_LIBRARY -I"$FT/include" -I"$B" -DFT_CONFIG_MODULES_H='"ftmodule_min.h"' -c "$FT/src/$s.c" -o "$B/ft_$(echo $s | tr / _).o"
done
for f in "$LH"/src/gumbo/*.c; do run $CC -O2 $S -w $GI -c "$f" -o "$B/gumbo_$(basename "$f" .c).o"; done
for f in "$LH"/src/*.cpp; do run $CXX -O2 $S -std=c++17 -w -I"$LH/include" -I"$LH/include/litehtml" $GI -c "$f" -o "$B/lh_$(basename "$f" .cpp).o"; done
for f in backlight data devui_ext drm_disp json key_input touch_input livewp selfcheck qr pinyin oper island plana linkd htmlmain; do
    run $CC -std=c11 -Os $S -Wall -Wextra -Wno-unused-parameter -D_GNU_SOURCE -I"$ROOT" -I"$ROOT/include" -I"$ROOT/third_party/stb" -I"$FT/include" -pthread -c "$ROOT/src/$f.c" -o "$B/$f.o"
done
run $CXX -std=c++17 -O2 $S -w -I"$ROOT/include" -I"$FT/include" -I"$LH/include" -I"$LH/include/litehtml" -I"$ROOT/third_party/stb" -c "$ROOT/src/html_view.cpp" -o "$B/html_view.o"
wait
$CXX -static "$B"/*.o -Wl,--gc-sections -s -pthread -lm -o "$OUT/zwrt-devui"
ls -l "$OUT/zwrt-devui"; file "$OUT/zwrt-devui"
