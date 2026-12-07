# Writing Host-Side Unit Tests

> A step-by-step guide to writing and running host (PC) unit tests for Bus Pirate 5/6/7 firmware logic — no hardware required.  
> Reference implementations: `tests/test_spsc_queue.c` + `tests/test_spsc_queue.sh`, `tests/test_i2s_loop.c` + `tests/test_i2s_loop.sh`

---

## Overview

Host-side tests compile firmware source **directly with the host `gcc`/`cc`** — no Pico SDK, no CMake, no cross-compiler. Each test is a standalone `.c` program plus a small shell script that builds and runs it. There is no test framework dependency; assertions and reporting live inside each test file.

### Current Test Inventory

| File | Unit under test | Harness style |
|------|-----------------|---------------|
| [`tests/test_spsc_queue.c`](../../tests/test_spsc_queue.c) | `src/spsc_queue.h` (lock-free queue) | Include header directly, mock SDK macros, pthreads simulate dual-core |
| [`tests/test_i2s_loop.c`](../../tests/test_i2s_loop.c) | `src/commands/i2s/loop.c` + parts of `src/lib/bp_args/bp_cmd.c` | `sed`-splice production code into `.inc` files, stub every external function |
| [`tests/test_vt100_keys.c`](../../tests/test_vt100_keys.c) | `src/lib/vt100_keys/vt100_keys.c` | Link the real source file alongside the test |
| [`tests/stubs/`](../../tests/stubs/) | — | Stub Pico SDK headers (`pico/stdlib.h`, `hardware/sync.h`) |

### When to Write a Host Test

| Testable on host | Needs real hardware (use HIL rig) |
|------------------|-----------------------------------|
| Pure logic: parsers, formatters, math (DSP, pitch/echo) | Protocol IO: SPI, I2C, UART transactions |
| Data structures: SPSC queue, ring buffers | Pin operations: `bio_put`, `bio_get` |
| Command-line parsing: `bp_cmd` flag/argument handling | ADC/AMUX voltage measurements |
| Command handlers (with all hardware calls stubbed) | Display/LCD updates |
| State machines, escape-sequence decoders | Timing-dependent behavior |

Rule of thumb: if the code's inputs and outputs are bytes/structs in memory and every hardware call can be replaced by a counter or canned return value, it can be host-tested.

---

## Step 1: Pick a Harness Pattern

Three proven patterns exist in `tests/`. Choose the lightest one that fits.

### Pattern A — Include the Unit Directly (header-only or self-contained code)

Used by `test_spsc_queue.c`. Define mocks for the few SDK primitives the unit uses, **before** including it:

```c
/* __dmb() -> GCC/Clang full memory fence (stronger than ARM DMB,     */
/* which is fine – if it passes here, the real DMB is sufficient)      */
#define __dmb() __sync_synchronize()

/* tight_loop_contents() -> compiler barrier + yield hint              */
static inline void tight_loop_contents(void) {
    __asm__ volatile("" ::: "memory");
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("pause");
#endif
}

/* Now include the unit under test.
 * Stub headers in tests/stubs/ satisfy the pico/stdlib.h and
 * hardware/sync.h includes without pulling in the real Pico SDK. */
#include "../src/spsc_queue.h"
```

### Pattern B — Link the Real Source File (self-contained `.c` with injectable callbacks)

Used by `test_vt100_keys.c`. Works when the production file has no SDK includes and takes its IO as function pointers:

```c
/*
 * Build and run:
 *   gcc -I../src -o test_vt100_keys test_vt100_keys.c ../src/lib/vt100_keys/vt100_keys.c && ./test_vt100_keys
 */
```

The test feeds input through fake callbacks (`fake_blocking`, `fake_try`) that replay a byte buffer.

### Pattern C — `sed`-Splice Production Code (file full of hardware includes)

Used by `test_i2s_loop.sh` when the unit under test (`src/commands/i2s/loop.c`) includes `hardware/pio.h`, `pirate.h`, etc. The script strips the `#include` lines and extracts only the needed functions into `.inc` files, which the test includes after defining stubs:

```sh
sed '/^#include /d' "$root/src/commands/i2s/loop.c" > "$tmpdir/loop_under_test.inc"
sed -n '/^static const char \*skip_ws(/,/^static bool tok_eq(/p' "$root/src/lib/bp_args/bp_cmd.c" | sed '$d' > "$tmpdir/args_under_test.inc"
```

The test file then supplies every symbol the spliced code references — types, enums, globals, and instrumented fakes that count calls:

```c
typedef unsigned int uint;
typedef int PIO;
#define count_of(a) (sizeof(a) / sizeof((a)[0]))
...
void i2s_in_start(void) { starts++; }
void i2s_in_stop(void) { stops++; }
uint8_t* mem_alloc(size_t bytes, uint32_t owner) {
    assert(owner == BP_BIG_BUFFER_I2S_AUDIO && bytes <= BIG_BUFFER_SIZE);
    allocations++;
    allocated_bytes = bytes;
    return fail_alloc ? NULL : storage;
}
...
#include "loop_under_test.inc"
```

This is the pattern for testing command handlers: the test toggles fakes (`fail_alloc`, `reject_frequency`, `help`), calls the real `loop_handler()`, then asserts on the counters.

---

## Step 2: Create a Stub Header (if needed)

When the unit under test `#include`s a Pico SDK header, add an **empty include-guarded stub** under `tests/stubs/` mirroring the SDK path. The stub satisfies the include; the actual mock functions/macros are defined in the test `.c` file before including the unit. The complete `tests/stubs/pico/stdlib.h`:

```c
/* Stub: pico/stdlib.h for host-side testing */
#ifndef _PICO_STDLIB_H
#define _PICO_STDLIB_H
/* tight_loop_contents() provided by test harness */
#endif
```

And `tests/stubs/hardware/sync.h`:

```c
/* Stub: hardware/sync.h for host-side testing */
#ifndef _HARDWARE_SYNC_H
#define _HARDWARE_SYNC_H
/* __dmb() provided by test harness */
#endif
```

| Rule | Why |
|------|-----|
| Keep stubs empty (guard + comment only) | Each test defines its own mocks with exactly the semantics it needs |
| Mirror the SDK include path (`pico/`, `hardware/`) | So `-Itests/stubs` resolves the production `#include` unchanged |
| Add a `/* ... provided by test harness */` comment | Tells the next author where the real mock lives |

New stubs follow the same shape, e.g. `tests/stubs/hardware/gpio.h` for code including `hardware/gpio.h`.

---

## Step 3: Write Assertions and Reporting

Two conventions coexist; match the complexity of your test.

### Convention 1 — Counting framework (`test_spsc_queue.c`)

Best for suites with many independent test cases. Each test function returns `TEST_PASS`/`TEST_FAIL`; macros count and print results:

```c
#define TEST_PASS  0
#define TEST_FAIL  1

static int tests_run    = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define RUN_TEST(fn)                                                    \
    do {                                                                \
        tests_run++;                                                    \
        printf("  [RUN]  %s\n", #fn);                                  \
        if ((fn)() == TEST_PASS) {                                      \
            tests_passed++;                                             \
            printf("  [PASS] %s\n", #fn);                               \
        } else {                                                        \
            tests_failed++;                                             \
            printf("  [FAIL] %s\n", #fn);                               \
        }                                                               \
    } while (0)

#define ASSERT_TRUE(cond, msg)                                          \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("    ASSERT FAILED: %s (%s:%d)\n",                   \
                   msg, __FILE__, __LINE__);                            \
            return TEST_FAIL;                                           \
        }                                                               \
    } while (0)
```

`main()` runs the suite and **returns non-zero on any failure** so the shell script fails:

```c
printf("\n=== Results: %d/%d passed", tests_passed, tests_run);
if (tests_failed > 0) {
    printf(", %d FAILED", tests_failed);
}
printf(" ===\n\n");
return tests_failed > 0 ? 1 : 0;
```

### Convention 2 — Plain `assert()` (`test_i2s_loop.c`, `test_vt100_keys.c`)

Best for dense behavioral tests; any failed `assert` aborts with file:line. End with a single summary line:

```c
int main(void) {
    test_signed_flags();
    test_echo();
    test_commands();
    test_pitch();
    puts("PASS: stereo pitch frequency, wrap/interpolation, echo, combined buffer limits, exit and failure cleanup");
}
```

---

## Step 4: Write the Build/Run Script

Each test gets a `tests/test_<name>.sh`. Simple form (`test_spsc_queue.sh`, one line):

```sh
cd /home/ian/bp5fw && gcc -O2 -Wall -Wextra -Wpedantic -pthread -Itests/stubs -o tests/test_spsc_queue tests/test_spsc_queue.c && ./tests/test_spsc_queue
```

Preferred portable form (`test_i2s_loop.sh`) — locates the repo root relative to the script, builds in a temp dir, cleans up on exit, and enables sanitizers:

```sh
#!/bin/sh
# Copyright (c) 2026 Bus Pirate (http://buspirate.com)
# SPDX-License-Identifier: MIT
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmpdir=$(mktemp -d)
trap 'rm -f "$tmpdir/loop_under_test.inc" "$tmpdir/args_under_test.inc" "$tmpdir/test_i2s_loop"; rmdir "$tmpdir"' EXIT HUP INT TERM
sed '/^#include /d' "$root/src/commands/i2s/loop.c" > "$tmpdir/loop_under_test.inc"
...
cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I"$root/src" -I"$tmpdir" "$root/tests/test_i2s_loop.c" \
    "$root/src/lib/bp_number/bp_number.c" -lm -o "$tmpdir/test_i2s_loop"
"$tmpdir/test_i2s_loop"
```

### Compiler Flag Cheat Sheet

| Flag | When needed |
|------|-------------|
| `-Itests/stubs` | Unit includes `pico/...` or `hardware/...` headers (Pattern A) |
| `-I"$root/src"` | Unit includes project headers by project-relative path (e.g. `lib/bp_args/bp_cmd.h`) |
| `-pthread` | Test simulates dual-core with producer/consumer threads |
| `-fsanitize=address,undefined` | Strongly recommended for new tests — catches buffer overruns and UB for free |
| `-Wall -Wextra -Werror` | Keep production-splice tests warning-clean |
| `-lm` | Test uses `math.h` (sin, pow, FFT verification, etc.) |

**Pitfall:** never add the real Pico SDK include path. If the compile fails on a missing `pico/...` or `hardware/...` header, either add a stub (Pattern A) or strip includes with `sed` (Pattern C). Pulling genuine SDK headers onto the host drags in ARM intrinsics that will not compile.

---

## Step 5: Run and Verify

```bash
cd tests && ./test_spsc_queue.sh
```

If the script lacks the execute bit, run it with `sh ./test_spsc_queue.sh`. Expected output shape (verified):

```
=== SPSC Queue Test Suite ===

-- Unit tests (single-threaded) --
  [RUN]  test_init
  [PASS] test_init
  ...
-- Stress tests (multi-threaded) --
  [RUN]  test_stress_small_queue
  [PASS] test_stress_small_queue
  ...
-- Throughput benchmark --
  [RUN]  test_throughput_benchmark
    20000000 bytes in 1.506 s  =>  13.3 M ops/s
  [PASS] test_throughput_benchmark

=== Results: 11/11 passed ===
```

The process exit code is `0` on success, non-zero on failure — scripts use `&&` chains or `set -eu` so CI sees failures.

---

## Limitations

- **No hardware access.** PIO, GPIO, ADC, DMA, flash, and USB behavior is faked; host tests prove logic, not electrical behavior.
- **Single-threaded unless simulated.** There is no second core; concurrency is modeled with pthreads (as `test_spsc_queue.c` does for the SPSC queue). A pthread mutex-free pass is strong evidence but not identical to RP2040/RP2350 memory ordering — the test maps `__dmb()` to the *stronger* `__sync_synchronize()`, so passing here means the real DMB is sufficient.
- **No shared framework or test runner.** Each test is self-contained; there is no CTest/CMake integration. Run scripts individually.
- **Timing is not representative.** Benchmarks (like the throughput test) measure host performance only.

### Beyond Host Tests: Hardware-in-the-Loop

For behavior that genuinely needs hardware — protocol transactions, pin states, terminal rendering — the project has a Python/pytest **HIL test rig** ([`docs/testing/hil_test_rig.md`](../../docs/testing/hil_test_rig.md)). It drives a real Bus Pirate over its three USB interfaces (terminal CDC, BPIO2 binary CDC, mass storage), parses VT100 output, and can flash a fresh `.uf2` before testing (`pytest tests/hil/ -v --uf2 build/src/bus_pirate5_rev10.uf2`). Write a host test first; escalate to HIL only when the logic cannot be isolated from hardware.

---

## Checklist for a New Test

1. Create `tests/test_<name>.c` — mocks first, then include/splice the unit under test, then test functions, then `main()` returning non-zero on failure.
2. Add empty stub headers to `tests/stubs/<path>/` only for SDK headers the unit includes (Pattern A).
3. Create `tests/test_<name>.sh` using the portable `test_i2s_loop.sh` shape with `set -eu`, sanitizers, and cleanup `trap`.
4. Include the standard copyright header (`// Copyright (c) ... Bus Pirate` + `SPDX-License-Identifier: MIT`) in new files.
5. Run it: `cd tests && sh ./test_<name>.sh` — confirm pass output and a non-zero exit when you deliberately break an assertion.

---

## Related Documentation

- [testing_guide.md](../../docs/testing/testing_guide.md) — Host-side testing reference (framework macros, stub table)
- [hil_test_rig.md](../../docs/testing/hil_test_rig.md) — Hardware-in-the-loop pytest rig
- [new_command_guide.md](new_command_guide.md) — Command handlers you may want to splice-test
- [build_system_guide.md](build_system_guide.md) — Firmware (cross) build system
- Source: [`tests/test_spsc_queue.c`](../../tests/test_spsc_queue.c), [`tests/test_spsc_queue.sh`](../../tests/test_spsc_queue.sh), [`tests/test_i2s_loop.c`](../../tests/test_i2s_loop.c), [`tests/test_i2s_loop.sh`](../../tests/test_i2s_loop.sh), [`tests/stubs/`](../../tests/stubs/)
