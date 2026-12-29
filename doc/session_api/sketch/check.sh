#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# Copyright 2026 Intel Corporation
#
# Compiles the sketch headers and every sample against the headers of this tree.

set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ln -s "$(realpath ../../../include)" "$tmp/mtl"
touch "$tmp/mtl_build_config.h" # meson makes it; the samples use no version

for file in samples/*.c; do
	echo "CC $file"
	gcc -std=gnu11 -Wall -Wextra -Werror -fsyntax-only -I"$tmp" -I. "$file"
done
echo "C99 and CXX: mtl_session_ipmx.h, mtl_time.h"
for lang in "gcc -std=c99 -x c" "g++ -x c++"; do
	echo '#include "mtl_session_ipmx.h"' | $lang -Wall -Wextra -Werror -fsyntax-only -I"$tmp" -I. -
done
