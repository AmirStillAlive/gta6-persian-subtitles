#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
MOD_DIR="$(cd -- "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="$MOD_DIR/build"
MODS_DIR="${MODS_DIR:-}"
ELF_PATH="${1:-}"

if [[ -z "$ELF_PATH" ]]; then
    echo "Usage: $0 <path/to/GTA-VI-PS5-Persian-Patch.elf>" >&2
    exit 1
fi
if [[ ! -f "$ELF_PATH" ]]; then
    echo "Error: file not found: $ELF_PATH" >&2
    exit 1
fi

TMP_DIR="$(mktemp -d /tmp/ps_zip_build.XXXXXX)"
trap 'rm -rf "$TMP_DIR"' EXIT

echo "[1/4] Compiling export_raw..."
/usr/bin/clang -O2 -Wall -Wextra -Werror -std=c11 \
    "$MOD_DIR/mem.c" "$MOD_DIR/pack.c" "$SCRIPT_DIR/export_raw.c" \
    -o "$TMP_DIR/export_raw"

echo "[2/4] Extracting subtitles.tsv and full font from ELF..."
"$TMP_DIR/export_raw" "$ELF_PATH" "$TMP_DIR/subtitles.tsv" "$TMP_DIR/full_font.gfx"

echo "[3/4] Stripping persian_font.gfx to used codepoints and creating persian_subtitles.zip..."
mkdir -p "$BUILD_DIR"
python3 - "$TMP_DIR/subtitles.tsv" "$TMP_DIR/full_font.gfx" "$TMP_DIR/persian_font.gfx" "$BUILD_DIR/persian_subtitles.zip" <<'EOF'
import struct, sys, zipfile

tsv_path, full_font_path, out_font_path, out_zip_path = sys.argv[1:5]

with open(tsv_path, "r", encoding="utf-8") as f:
    tsv_text = f.read()

used_cps = {ord(ch) for ch in tsv_text if ord(ch) >= 0x0600 or ord(ch) in (0x00ab, 0x00bb)}
print(f"Distinct Persian/Arabic codepoints used in TSV: {len(used_cps)}")

with open(full_font_path, "rb") as f:
    data = f.read()

if data[:3] != b"GFX":
    raise RuntimeError(f"Expected uncompressed GFX, got {data[:3]!r}")

def rect_len(buf, off):
    nbits = buf[off] >> 3
    return (5 + 4 * nbits + 7) // 8

hdr_end = 8 + rect_len(data, 8) + 4
out = bytearray(data[:hdr_end])

pos = hdr_end
font_count = 0
kept_total = 0
while pos + 2 <= len(data):
    tag_start = pos
    tc = struct.unpack_from("<H", data, pos)[0]
    pos += 2
    tt = tc >> 6
    tl = tc & 0x3f
    if tl == 0x3f:
        tl = struct.unpack_from("<I", data, pos)[0]
        pos += 4
    body = data[pos:pos + tl]
    raw_tag = data[tag_start:pos + tl]
    pos += tl

    if tt == 75:  # DefineFont3
        fid, flags, lang, nlen = struct.unpack_from("<HBBB", body, 0)
        name = body[5:5 + nlen]
        ng = struct.unpack_from("<H", body, 5 + nlen)[0]
        has_layout = bool(flags & 0x80)
        wide_off = bool(flags & 0x08)
        wide_codes = bool(flags & 0x04)

        o = 5 + nlen + 2
        if wide_off:
            offs = [struct.unpack_from("<I", body, o + i * 4)[0] for i in range(ng)]
            ct_rel = struct.unpack_from("<I", body, o + ng * 4)[0]
        else:
            offs = [struct.unpack_from("<H", body, o + i * 2)[0] for i in range(ng)]
            ct_rel = struct.unpack_from("<H", body, o + ng * 2)[0]

        ct_off = o + ct_rel
        if wide_codes:
            codes = [struct.unpack_from("<H", body, ct_off + i * 2)[0] for i in range(ng)]
            after_ct = ct_off + ng * 2
        else:
            codes = [body[ct_off + i] for i in range(ng)]
            after_ct = ct_off + ng

        layout_hdr = None
        advs = []
        bounds = []
        if has_layout:
            layout_hdr = body[after_ct:after_ct + 6]
            adv_off = after_ct + 6
            advs = [body[adv_off + i * 2:adv_off + i * 2 + 2] for i in range(ng)]
            bp = adv_off + ng * 2
            for _ in range(ng):
                rl = rect_len(body, bp)
                bounds.append(body[bp:bp + rl])
                bp += rl

        kept = []
        for i in range(ng):
            if codes[i] in used_cps:
                s0 = o + offs[i]
                s1 = o + (offs[i + 1] if i + 1 < ng else ct_rel)
                kept.append((
                    codes[i],
                    body[s0:s1],
                    advs[i] if has_layout else b"\x00\x00",
                    bounds[i] if has_layout else b"\x00",
                ))
        kept.sort(key=lambda x: x[0])
        kng = len(kept)

        new_flags = flags | 0x0c  # force WideOffsets | WideCodes
        nb = bytearray()
        nb += struct.pack("<HBBB", fid, new_flags, lang, nlen)
        nb += name
        nb += struct.pack("<H", kng)

        off_tbl_bytes = (kng + 1) * 4
        cur = off_tbl_bytes
        for _, sh, _, _ in kept:
            nb += struct.pack("<I", cur)
            cur += len(sh)
        nb += struct.pack("<I", cur)  # code_table_offset
        for _, sh, _, _ in kept:
            nb += sh
        for cp, _, _, _ in kept:
            nb += struct.pack("<H", cp)
        if has_layout:
            nb += layout_hdr
            for _, _, adv, _ in kept:
                nb += adv
            for _, _, _, bnd in kept:
                nb += bnd
            nb += struct.pack("<H", 0)  # kerning_count = 0

        out += struct.pack("<HI", (75 << 6) | 0x3f, len(nb))
        out += nb
        font_count += 1
        kept_total += kng
    else:
        out += raw_tag

    if tt == 0:
        break

struct.pack_into("<I", out, 4, len(out))
with open(out_font_path, "wb") as f:
    f.write(out)

print(f"Wrote stripped {out_font_path}: {len(out)} bytes ({font_count} fonts, {kept_total} total glyphs)")

with zipfile.ZipFile(out_zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
    zf.write(tsv_path, arcname="subtitles.tsv")
    zf.write(out_font_path, arcname="persian_font.gfx")

import os
print(f"Created {out_zip_path}: {os.path.getsize(out_zip_path)} bytes")
EOF

if [[ -n "$MODS_DIR" ]]; then
    echo "[4/4] Installing to $MODS_DIR..."
    mkdir -p "$MODS_DIR"
    cp -f "$BUILD_DIR/persian_subtitles.zip" "$MODS_DIR/persian_subtitles.zip"
    ls -lh "$BUILD_DIR/persian_subtitles.zip" "$MODS_DIR/persian_subtitles.zip"
else
    echo "Built: $BUILD_DIR/persian_subtitles.zip (set MODS_DIR=... to auto-install)"
    ls -lh "$BUILD_DIR/persian_subtitles.zip"
fi
