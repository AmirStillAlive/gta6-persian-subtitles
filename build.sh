#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

BUILD_DIR="$SCRIPT_DIR/build"
MODS_DIR="${MODS_DIR:-}"

mkdir -p "$BUILD_DIR"
rm -f "$BUILD_DIR"/*.obj "$BUILD_DIR/kernel32.lib" "$BUILD_DIR/persian_subtitles.dll"

echo "[1/4] Generating kernel32.lib..."
/usr/bin/llvm-lib /DEF:kernel32.def /MACHINE:X64 /OUT:"$BUILD_DIR/kernel32.lib"

CFLAGS=(
    --target=x86_64-pc-windows-msvc
    -O2
    -Wall
    -Wextra
    -Werror
    -Wframe-larger-than=3072
    -std=c11
    -ffreestanding
    -fno-stack-protector
    -mno-stack-arg-probe
    -fno-builtin
    -mno-red-zone
    -D_WIN32
)

SRCS=(
    mem.c
    pack.c
    gfx_merge.c
    zip_pack.c
    filter.c
    config.c
    log.c
    dllmain.c
)

OBJS=()
echo "[2/4] Compiling C sources..."
for src in "${SRCS[@]}"; do
    obj="$BUILD_DIR/${src%.c}.obj"
    /usr/bin/clang "${CFLAGS[@]}" -c "$src" -o "$obj"
    OBJS+=("$obj")
done

echo "[3/4] Linking persian_subtitles.dll..."
/usr/bin/lld-link \
    /DLL \
    /NODEFAULTLIB \
    /ENTRY:DllMain \
    /SUBSYSTEM:WINDOWS \
    /MACHINE:X64 \
    /OUT:"$BUILD_DIR/persian_subtitles.dll" \
    "${OBJS[@]}" \
    "$BUILD_DIR/kernel32.lib"

if [[ -n "$MODS_DIR" ]]; then
    echo "[4/4] Installing to $MODS_DIR..."
    mkdir -p "$MODS_DIR"
    cp -f "$BUILD_DIR/persian_subtitles.dll" "$MODS_DIR/persian_subtitles.dll"
    if [[ ! -f "$MODS_DIR/persian_subtitles.ini" ]]; then
        cp "$SCRIPT_DIR/persian_subtitles.ini" "$MODS_DIR/persian_subtitles.ini"
    fi
    ls -la "$BUILD_DIR/persian_subtitles.dll" "$MODS_DIR"
else
    echo "Built: $BUILD_DIR/persian_subtitles.dll (set MODS_DIR=... to auto-install)"
    ls -la "$BUILD_DIR/persian_subtitles.dll"
fi
