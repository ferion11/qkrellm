#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compiles the ABI 1.0 layout pins (tests/abi/abi_layout.h) for a 32-bit target: the 32-bit
# half of the pins is otherwise never compiled on a 64-bit machine. Syntax only, freestanding
# (no 32-bit C library needed). Exit 77 (skipped) when the compiler has no -m32 at all.
#   scripts/check-abi-32bit.sh CC SOURCE_DIR
set -eu
cc=${1:?usage: check-abi-32bit.sh CC SOURCE_DIR}
src=${2:?usage: check-abi-32bit.sh CC SOURCE_DIR}
if ! printf 'int x;\n' | "$cc" -m32 -ffreestanding -fsyntax-only -x c - 2>/dev/null; then
    echo "skipped: $cc cannot target 32-bit"
    exit 77
fi
"$cc" -m32 -std=c11 -Wpedantic -Werror -ffreestanding -fsyntax-only -I"$src/include" \
    -x c "$src/tests/abi/abi_layout.h"
echo "ok: ABI 1.0 layout pins hold on a 32-bit target"
