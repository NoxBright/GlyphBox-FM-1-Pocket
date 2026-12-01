#!/bin/sh
# SPDX-License-Identifier: MIT
# GlyphBox for the M-VAVE FM-1: builds the app image with JieLi's pi32v2 Clang (Linux or WSL).
#   sh fm1/build.sh [APP]     APP = p0test (default): fm1/APP.c is the program
# Output in build/fm1/: APP.elf, APP.bin (the image the loader enters at 0x02000120), APP.map, APP.dis.
set -eu
cd "$(dirname "$0")"
app=${1:-p0test}
tc=${JIELI_TOOLCHAIN:-"$HOME/.jieli/toolchain"}
cc="$tc/pi32v2/bin/clang"
out=../build/fm1
mkdir -p "$out"

# The Torrent glyphs (CC0) as C.
sed -n '/^inline constexpr uint8_t kTorrentGlyphs/,/^};/p' ../assets/fonts/torrent_6x7.h |
    sed 's/^inline constexpr/static const/' > "$out/font.inc"

flags="-target pi32v2 -mcpu=r3 -mfprev1 -ffp-contract=off -Os -std=c11 -ffreestanding -fno-builtin
       -ffunction-sections -fdata-sections -Wall -Wextra -Werror -I. -I$out"
objs=""
"$cc" -target pi32v2 -c board/crt0.S -o "$out/crt0.o"
for src in board/board.c board/lcd.c board/keys.c board/audio.c board/flash.c "$app.c"; do
    obj="$out/$(basename "$src" .c).o"
    # shellcheck disable=SC2086
    "$cc" $flags -c "$src" -o "$obj"
    objs="$objs $obj"
done
# shellcheck disable=SC2086
"$tc/pi32v2/bin/ld" --gc-sections -e _start -T board/glyphbox.ld -Map "$out/$app.map" \
    "$out/crt0.o" $objs -o "$out/$app.elf"

# The image: .text, then each section the linker placed after it in flash, at its load address
# (the linker script's _NAME_load symbols; the image starts at 0x02000120).
od="$tc/common/bin/objdump"
oc="$tc/common/bin/objcopy"
"$od" -t "$out/$app.elf" > "$out/$app.sym"
"$od" -h "$out/$app.elf" > "$out/$app.sections"
"$oc" -O binary -j .text "$out/$app.elf" "$out/$app.bin"
for pair in ram_text:_ram_text_load fast_text:_fast_text_load data:_data_load; do
    section=${pair%%:*}
    symbol=${pair#*:}
    size=$(awk -v n=".$section" '$2 == n { print $3 }' "$out/$app.sections")
    [ -n "$size" ] && [ $((0x$size)) -gt 0 ] || continue
    load=$(awk -v s="$symbol" '$NF == s { print $1 }' "$out/$app.sym")
    offset=$((0x$load - 0x02000120))
    "$oc" -O binary -j ".$section" "$out/$app.elf" "$out/$section.part"
    dd if="$out/$section.part" of="$out/$app.bin" bs=1 seek="$offset" conv=notrunc status=none
    rm "$out/$section.part"
done
# For fm1-emu's --bin, which maps an image at 0x02000000: the same image 0x120 bytes in
# (run it with --entry 0x02000120).
{ head -c 288 /dev/zero; cat "$out/$app.bin"; } > "$out/$app.xip"
"$od" -d "$out/$app.elf" > "$out/$app.dis"
grep -E '^ +[0-9]+ \.' "$out/$app.sections" || true
echo "$out/$app.bin: $(wc -c < "$out/$app.bin") bytes"
