#!/bin/sh
# Copyright (c) 2026 Bus Pirate (http://buspirate.com)
# SPDX-License-Identifier: MIT
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmpdir=$(mktemp -d)
trap 'rm -f "$tmpdir/ardulink_binmode_under_test.inc" "$tmpdir/test_ch32_ardulink_binmode"; rmdir "$tmpdir"' EXIT HUP INT TERM
sed '/^#include /d' \
    "$root/src/lib/arduino-ch32v003-swio/arduino_ch32v003.c" \
    > "$tmpdir/ardulink_binmode_under_test.inc"
cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I"$root/src" -I"$tmpdir" \
    "$root/tests/test_ch32_ardulink_binmode.c" \
    -o "$tmpdir/test_ch32_ardulink_binmode"
"$tmpdir/test_ch32_ardulink_binmode"
