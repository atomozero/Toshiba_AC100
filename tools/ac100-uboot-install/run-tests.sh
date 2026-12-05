#!/bin/bash
# Copyright 2026, Andrea Bernardi
# SPDX-License-Identifier: MIT
#
# run-tests.sh <u-boot tree> <boot0> <boot1> <first 16 MB of the user area> <u-boot.bin>
#
# Builds the BCT logic of the "ac100_uboot" command (board/compal/paz00/
# ac100_bct.c, with U-Boot's own software AES) for the host, and compares
# what it plans for these dumps with make-bct.py, the reference made from
# the BCT that first started U-Boot from the eMMC of an AC100.
set -e
U=$(realpath "$1"); shift
HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/shim/linux"
touch "$W/shim/display_options.h" "$W/shim/log.h" "$W/shim/linux/string.h"
cp "$U/include/uboot_aes.h" "$W/shim/"
printf '#include <stdint.h>\n#include <string.h>\ntypedef uint8_t u8; typedef uint32_t u32;\n#define CONFIG_IS_ENABLED(x) 0\n' > "$W/shim/shim.h"
gcc -O2 -Wall -DUSE_HOSTCC -include "$W/shim/shim.h" -I"$W/shim" \
	-I"$U/board/compal/paz00" -o "$W/test-bct" "$HERE/test-bct.c" \
	"$U/board/compal/paz00/ac100_bct.c" "$U/lib/aes.c"
"$W/test-bct" "$@" "$W/c-bct" "$W/c-boot1" || exit $?
python3 "$HERE/make-bct.py" "$@" "$W/py-bct" "$W/py-boot1"
cmp "$W/c-bct" "$W/py-bct" && cmp "$W/c-boot1" "$W/py-boot1" \
	&& echo "same BCT and boot1 start as make-bct.py"
