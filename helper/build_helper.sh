#!/bin/bash
# build_helper.sh - build Cover Flow Pro's VSH plugin (helper/cfp_helper.c)
# with the open-source PS3DK toolchain (FirebirdTA01/PS3DK v0.33.0):
#   /opt/ps3dk/ps3dev   the Linux PPU toolchain (ps3dev-ppu.tar.xz) with the
#                       host tools in bin/ (ps3-sdk-tools-...-linux-x86_64)
#   /opt/ps3dk/win/ps3-sdk-v0.33.0-windows-x86_64   the release's prebuilt
#                       SDK runtime (headers, lv2-prx.* , liblv2prx), taken
#                       from the Windows zip: PPU files, not Windows programs
#   /opt/ps3dk/src/ps3-sdk-src-v0.33.0   the SDK sources (sdk/include)
# The steps are PS3DK's ps3_add_prx (cmake/ps3-self.cmake) by hand:
# compile, link with lv2-prx.specs / lv2-prx.ld, prx-gen build + check,
# make_sprx (signed .sprx).
# Output: helper/build/cfp_helper.sprx
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
W=${PS3DK_RUNTIME:-/opt/ps3dk/win/ps3-sdk-v0.33.0-windows-x86_64}
S=${PS3DK_SRC:-/opt/ps3dk/src/ps3-sdk-src-v0.33.0}
export PS3DEV=${PS3DK_DEV:-/opt/ps3dk/ps3dev}
export PS3DK=$W
export PATH=$PS3DEV/bin:$PS3DEV/ppu/bin:$PATH
OUT=${HELPER_OUT:-$HERE/build}
mkdir -p "$OUT"
CC=powerpc64-ps3-elf-gcc
# 0.2: the XMB's paf imports (View_Find, plugin_GetInterface) as a stub archive
nidgen archive --input "$HERE/paf_stub.yaml" --toolchain-bin "$PS3DEV/ppu/bin" --out-dir "$OUT/stubs" --abi ilp32 2>/dev/null
$CC -std=c11 -O2 -Wall -Wextra -fno-jump-tables -I"$S/sdk/include" -c "$HERE/cfp_helper.c" -o "$OUT/cfp_helper.o"
$CC -specs="$W/ppu/lib/lv2-prx.specs" -nostartfiles -Wl,-q -Wl,-T,"$W/ppu/lib/lv2-prx.ld" \
    "$OUT/cfp_helper.o" "$W/ppu/lib/lv2-prx-crt.o" -L"$OUT/stubs" -lpaf_stub -L"$W/ppu/lib" -llv2prx -o "$OUT/cfp_helper.elf"
prx-gen build "$OUT/cfp_helper.elf" -o "$OUT/cfp_helper.prx" > "$OUT/prx-gen.log"
prx-gen check "$OUT/cfp_helper.prx" >> "$OUT/prx-gen.log"
make_sprx "$OUT/cfp_helper.prx" "$OUT/cfp_helper.sprx" > /dev/null
tail -1 "$OUT/prx-gen.log"
ls -la "$OUT/cfp_helper.sprx"
