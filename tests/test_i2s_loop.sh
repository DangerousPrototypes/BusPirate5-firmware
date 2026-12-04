#!/bin/sh
# Copyright (c) 2026 Bus Pirate (http://buspirate.com)
# SPDX-License-Identifier: MIT
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmpdir=$(mktemp -d)
trap 'rm -f "$tmpdir/loop_under_test.inc" "$tmpdir/args_under_test.inc" "$tmpdir/test_i2s_loop"; rmdir "$tmpdir"' EXIT HUP INT TERM
sed '/^#include /d' "$root/src/commands/i2s/loop.c" > "$tmpdir/loop_under_test.inc"
sed -n '/^static const char \*skip_ws(/,/^static bool tok_eq(/p' "$root/src/lib/bp_args/bp_cmd.c" | sed '$d' > "$tmpdir/args_under_test.inc"
sed -n '/^static const bp_command_opt_t \*find_opt_in_def(/,/^bool bp_cmd_get_action(/p' "$root/src/lib/bp_args/bp_cmd.c" | sed '$d' >> "$tmpdir/args_under_test.inc"
sed -n '/^bool bp_cmd_get_int32(/,/^}/p' "$root/src/lib/bp_args/bp_cmd.c" >> "$tmpdir/args_under_test.inc"
cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I"$root/src" -I"$tmpdir" "$root/tests/test_i2s_loop.c" \
    "$root/src/lib/bp_number/bp_number.c" -lm -o "$tmpdir/test_i2s_loop"
"$tmpdir/test_i2s_loop"
