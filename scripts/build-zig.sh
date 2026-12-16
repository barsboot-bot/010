#!/bin/sh
# Cross-builds ds4hub.exe (x86_64 Windows GUI) from Linux with zig's bundled clang/lld,
# mingw-w64 headers/libraries and zig's rc resource compiler.
#
#   sh scripts/build-zig.sh /path/to/zig /path/to/out/ds4hub.exe
#
# ZIG defaults to `zig` from PATH; OUT defaults to dist/ds4hub.exe.
# No Visual Studio, MinGW installation or Wine is needed: zig ships the Windows headers,
# import libraries and CRT. The result embeds the icon, manifest and VERSIONINFO from
# app/app.rc (compiled by `zig rc`) and links as a Windows GUI subsystem PE64.
set -eu

ZIG="${1:-zig}"
OUT="${2:-dist/ds4hub.exe}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

BUILD="$(mktemp -d "${TMPDIR:-/tmp}/ds4hub-build.XXXXXX")"
trap 'rm -rf "$BUILD"' EXIT

# ViGEmClient includes <Windows.h> with a capital W (fine on Windows, but zig on a
# case-sensitive filesystem only has windows.h). A tiny shim folder fixes the case.
mkdir -p "$BUILD/shim"
printf '#include <windows.h>\n' > "$BUILD/shim/Windows.h"
printf '#include <setupapi.h>\n' > "$BUILD/shim/SetupAPI.h"

RES="$BUILD/app.res"
OBJS=""
for src in config ds4 hid mapping vigem hidhide input mouse audio app ui main; do
    echo "  CXX  app/src/$src.cpp"
    "$ZIG" c++ -target x86_64-windows-gnu -O2 -std=c++17 -DUNICODE -D_UNICODE \
        -Iapp/src -Iapp/third_party/ViGEmClient/include \
        -c "app/src/$src.cpp" -o "$BUILD/$src.o"
    OBJS="$OBJS $BUILD/$src.o"
done
echo "  CXX  app/third_party/ViGEmClient/src/ViGEmClient.cpp"
"$ZIG" c++ -target x86_64-windows-gnu -O2 -std=c++17 -DUNICODE -D_UNICODE \
    -I"$BUILD/shim" -Iapp/third_party/ViGEmClient/include -Iapp/third_party/ViGEmClient/src \
    -c app/third_party/ViGEmClient/src/ViGEmClient.cpp -o "$BUILD/ViGEmClient.o"
OBJS="$OBJS $BUILD/ViGEmClient.o"

echo "  RC   app/app.rc"
( cd app && "$ZIG" rc app.rc "$RES" )

mkdir -p "$(dirname "$OUT")"
echo "  LINK $OUT"
# shellcheck disable=SC2086
"$ZIG" c++ -target x86_64-windows-gnu -O2 -municode -Wl,--subsystem,windows \
    -o "$OUT" $OBJS "$RES" \
    -lcomctl32 -lcomdlg32 -lole32 -loleaut32 -luuid -lshell32 -lshlwapi -ladvapi32 \
    -lgdi32 -luser32 -lbthprops -lhid -lsetupapi -lwinmm

echo "Built $OUT ($(wc -c < "$OUT") bytes)"
