# Debugging Bus Pirate Firmware

> A guide to the debugging workflows available for Bus Pirate 5/6/7 firmware: debug print facilities, SEGGER RTT over SWD, flash/iteration loops, and crash capture.  
> Reference files: [`hacks/rtt_debugging.md`](../../hacks/rtt_debugging.md), `src/debug_rtt.h`, `src/debug_rtt.c`, `src/debug_uart.c`, `src/pirate/hardfault.c`

---

## Overview

The firmware runs dual-core (Core 0 = UI/commands, Core 1 = LCD/USB/RX) on RP2040/RP2350, which constrains debugging: `printf()` goes to the USB CDC terminal and is **not usable during early boot**. From `main()` in `src/pirate.c`:

```c
// N.B. -- printf() can ***NOT*** be used until after
//         both cores are in their infinite loops.
//         Use RTT for early boot debugging / status messages.
SEGGER_RTT_Init();
```

### Choosing a Debug Method

| Method | Best for | Hardware needed | Key limitation |
|--------|----------|-----------------|----------------|
| **Terminal `printf()`** (USB CDC 0) | User-visible output, quick checks in command handlers | None (USB cable) | Unusable before both cores reach their main loops; lost if USB/CDC breaks |
| **RTT debug macros** (`PRINT_*`, `BP_DEBUG_PRINT`) | Early boot, crashes, USB/CDC failures, per-category tracing | SWD probe (CMSIS-DAP, e.g. Pi Debug Probe) + OpenOCD | Requires soldered/pogo SWD connection; RP2350 needs pre-release OpenOCD |
| **Debug UART** (TX-only on IO pins) | Developer output without a debug probe | USB-serial adapter on IO pins | Must be enabled in config; consumes bufio pins; 115200 baud |
| **HIL test rig** (`tests/hil/`) | Automated verification of firmware behavior on real hardware | A Bus Pirate + USB | Tests observable behavior only, not internal state |
| **Host unit tests** (`tests/`) | Pure-logic code (e.g. SPSC queue) | None | Only hardware-independent code; stubs in `tests/stubs/` |

---

## Debug Print Facilities

### RTT Debug Macros (`src/debug_rtt.h`)

All firmware debug output goes through `BP_DEBUG_PRINT(level, category, ...)`, which writes to SEGGER RTT channel 0:

```c
#define BP_DEBUG_PRINT(_LEVEL, _CATEGORY, ...) \
    do {                                                \
        if (bp_debug_should_print(_LEVEL, _CATEGORY)) { \
            SEGGER_RTT_printf(0, __VA_ARGS__);          \
        }                                               \
    } while (0);
```

**Levels** (from `_bp_debug_level_enum_t`): `FATAL`, `ERROR`, `WARNING`, `INFO`, `VERBOSE`, `DEBUG`, `NEVER`. Fatal messages always print, regardless of category settings.

**Categories** (from `_bp_debug_category_enum_t`, max 32): `CATCHALL` (0), `EARLY_BOOT` (1), `ONBOARD_PIXELS` (2), `ONBOARD_STORAGE` (3), `TEMP` (31). Many more are stubbed out as comments, ready to be enabled.

**Shorthand macros** use a default category (`BP_DEBUG_CAT_TEMP` unless overridden):

```c
PRINT_FATAL(...)   // BP_DEBUG_LEVEL_FATAL
PRINT_ERROR(...)
PRINT_WARNING(...)
PRINT_INFO(...)
PRINT_VERBOSE(...)
PRINT_DEBUG(...)
```

A source file that is primarily one category can redirect all its `PRINT_*` macros by defining, **before including headers**:

```c
#define BP_DEBUG_OVERRIDE_DEFAULT_CATEGORY BP_DEBUG_CAT_ONBOARD_PIXELS
```

**Runtime filtering** lives in `src/debug_rtt.c`: `_DEBUG_ENABLED_CATEGORIES` is a bitmask of enabled categories, and `_DEBUG_LEVELS[32]` holds a per-category maximum level. Defaults enable `CATCHALL`, `EARLY_BOOT`, `ONBOARD_STORAGE`, and `TEMP`:

```c
bp_debug_level_t _DEBUG_LEVELS[32] = {
    [E_DEBUG_CAT_CATCHALL       ] = BP_DEBUG_LEVEL_FATAL,
    [E_DEBUG_CAT_EARLY_BOOT     ] = BP_DEBUG_LEVEL_VERBOSE,
    [E_DEBUG_CAT_ONBOARD_PIXELS ] = BP_DEBUG_LEVEL_VERBOSE,
    [E_DEBUG_CAT_ONBOARD_STORAGE] = BP_DEBUG_LEVEL_VERBOSE,
    [E_DEBUG_CAT_TEMP           ] = BP_DEBUG_LEVEL_DEBUG,
};
```

To see verbose output from a new subsystem, add a category to `debug_rtt.h` and enable it in these two tables, or just use `PRINT_DEBUG` (the `TEMP` category) for temporary instrumentation.

### Assertion Macros

`src/debug_rtt.h` also provides assertions that print to RTT even in `NDEBUG` builds:

- `BP_ASSERT(cond)` — prints `ASSERTION FAILED: file:line` then `hard_assert(false)`
- `BP_ASSERT_CORE0()` / `BP_ASSERT_CORE1()` — enforce which core code runs on; fatal after init, warning-only during init (tracked via `bp_mark_system_initialized()`)

### Debug UART (`src/debug_uart.c`)

A developer-facing, TX-only UART on the IO pins (115200 baud), initialized at boot when enabled:

```c
// a transmit only uart for developers to debug (on IO pins)
if (system_config.debug_uart_enable) {
    debug_uart_init(system_config.debug_uart_number, true, true, false);
}
```

`system_config.debug_uart_enable` and `debug_uart_number` (0 or 1) persist in `bpconfig.bp` on the storage (see `src/pirate/storage.c`). A second option, `system_config.terminal_uart_enable`, duplicates the terminal on a UART instead. Developers can emit characters with `debug_tx(char c)` / read with `debug_rx(char* c)`.

---

## RTT Setup End-to-End

RTT (Real Time Transfer) streams debug output through the SWD debug port — it works from the first instruction after `SEGGER_RTT_Init()`, even when USB CDC is broken. Full walkthrough: [`hacks/rtt_debugging.md`](../../hacks/rtt_debugging.md).

**Hardware**: a CMSIS-DAP SWD probe (Raspberry Pi Debug Probe, or a Pico/RP2040 running probe firmware) wired to the Bus Pirate's SWD pins. A J-Link is possible "but requires an adapter to force the VTRef voltage". **Software**: OpenOCD (RP2040) or a pre-release OpenOCD `0.12.0+dev` (RP2350 / BP5XL / BP6), plus `telnet`. At least three shells are needed.

### Shell 1 — OpenOCD server

```bash
# RP2040 (Bus Pirate 5)
openocd -f interface/cmsis-dap.cfg -f target/rp2040.cfg -c "adapter speed 5000"

# RP2350 (BP5XL/BP6) — pre-release OpenOCD, run from its scripts folder
pushd ~/.pico-sdk/openocd/0.12.0+dev/scripts
../openocd -f ./interface/cmsis-dap.cfg -f ./target/rp2350.cfg -c "adapter speed 5000"
```

### Shell 2 — OpenOCD control (`telnet localhost 4444`)

Flash, reset, and attach RTT in one script (RP2040 shown; for RP2350 use `rp2350.dap.core1` / `rp2350.dap.core0` and the `bus_pirate6.elf` path):

```
reset halt
rtt stop
program ./build_rp2040/src/bus_pirate5_rev10.elf
reset halt
rp2040.core1 arp_reset assert 0
rp2040.core0 arp_reset assert 0
sleep 500
rtt setup 0x20000000 0x100000 "SEGGER RTT"
rtt start

rtt server start 4321 0
```

The `rtt setup` command searches RAM (base `0x20000000`, length `0x100000`) for the `"SEGGER RTT"` control block; the `sleep 500` gives the firmware time to initialize it.

### Shell 3 — View output

```bash
telnet localhost 4321
```

### RTT channel 0 is bidirectional

Buffer sizes come from `src/lib/rtt/Config/SEGGER_RTT_Conf.h`: `BUFFER_SIZE_UP` = 1024 bytes (target→host), `BUFFER_SIZE_DOWN` = 16 bytes (host→target). Characters typed into the telnet session are fed into the terminal RX queue by `rx_from_rtt_terminal()` in `src/usb_rx.c` (polled from Core 1), so **the Bus Pirate terminal is usable over RTT** even without USB.

---

## Flashing / Iteration Loop

| Method | Command | Notes |
|--------|---------|-------|
| **`$` command** | type `$` at the Bus Pirate prompt | `cmd_mcu_jump_to_bootloader_handler()` (`src/commands/global/cmd_mcu.c`) ejects the MSC drive then calls `reset_usb_boot(0x00, 0x00)`; a `RPI-RP2` / `RP2350` / `BP_BOOT` disk appears |
| **UF2 drag-drop** | copy `build_*/src/<target>.uf2` to the boot disk | Also reachable by holding the BOOT button during power-on |
| **picotool** | `picotool load firmware.uf2 -f` | Preferred for automation — no mount needed, handles reboot; `picotool reboot -f -u` enters bootloader from running firmware |
| **OpenOCD** | `program ./build_rp2040/src/bus_pirate5_rev10.elf` (telnet :4444) | Fastest loop while RTT-debugging; no bootloader round-trip |
| **`reboot` command** | type `reboot` at the prompt | Watchdog reset (`mcu_reset()`), no reflash — useful to re-observe boot over RTT |

A typical manual iteration loop without a debug probe:

```bash
cmake --build ./build_rp2040 --parallel --target bus_pirate5_rev10
# at the Bus Pirate prompt: $
cp build_rp2040/src/bus_pirate5_rev10.uf2 /media/$USER/RPI-RP2/
```

With a debug probe attached, re-run the Shell 2 script above instead — it reflashes and re-attaches RTT in one step. The `.elf` output is "Debug format for use with GDB/OpenOCD" (see the build system guide).

---

## Capturing Crashes

### HardFault handler (`src/pirate/hardfault.c`)

The firmware overrides the weak `isr_hardfault` from `pico_crt0`. On a hard fault, it aborts all in-flight DMA and **blinks every RGB LED solid red forever** (~200 ms on/off), using direct PIO register writes with no heap/stack dependencies:

```c
void __attribute__((naked)) isr_hardfault(void) { ... }
static void __attribute__((noreturn, used)) hardfault_handler_c(void) { ... }
```

Blinking red LEDs = the firmware crashed. The handler does **not** dump registers; to get a backtrace, attach OpenOCD/GDB using the `.elf`, or bisect with `PRINT_*` RTT messages.

### Assertion failures (`src/debug_rtt.c`)

The firmware overrides the Pico SDK's weak assert hooks so failures are visible on **both** RTT and the terminal:

```c
void __assert_func(const char *file, int line, const char *func, const char *failedexpr) {
    BP_DEBUG_PRINT(BP_DEBUG_LEVEL_FATAL, BP_DEBUG_CAT_CATCHALL,
        "assertion \"%s\" failed: file \"%s\", line %d%s%s\n", ...);
    printf("assertion \"%s\" failed: ...");
    exit(1);
}
void hard_assertion_failure(void) {
    BP_DEBUG_PRINT(BP_DEBUG_LEVEL_FATAL, ..., "hard_assert() failed\n");
    panic("Hard assert");
}
```

Because `FATAL`-level messages bypass all category filters, assertion output always reaches an attached RTT session — making RTT the method of choice for intermittent crashes.

---

## Hardware-in-the-Loop Verification

For verifying firmware *behavior* (rather than tracing code), the repo includes a Python/pytest HIL rig — see [`docs/testing/hil_test_rig.md`](../../docs/testing/hil_test_rig.md). In brief: the Bus Pirate exposes three USB interfaces (CDC 0 terminal, CDC 1 BPIO2 binary, MSC storage); the rig drives the terminal with VT100 parsing and prompt detection, can flash a `.uf2` first (`pytest tests/hil/ -v --uf2 build/src/bus_pirate5_rev10.uf2`), and asserts on command output.

The full build → bootloader → flash → test pipeline (including entering the bootloader programmatically via the BPIO2 `hardware_bootloader` command) is described in [`docs/testing/test_fixture_pipeline.md`](../../docs/testing/test_fixture_pipeline.md).

For hardware-independent logic, host-side unit tests run on the PC with stubs from `tests/stubs/`:

```bash
cd tests && ./test_spsc_queue.sh
```

See [`docs/testing/testing_guide.md`](../../docs/testing/testing_guide.md).

---

## Method Limitations Summary

- **Terminal `printf()`** — dead during early boot and inside tight/IRQ paths before cores are looping; disappears entirely if the bug breaks USB enumeration.
- **RTT** — needs physical SWD access and OpenOCD; RP2350 boards require pre-release OpenOCD 0.12.0+dev; 1 KB up-buffer can drop data in bursts; output filtered by category/level tables in `debug_rtt.c`.
- **Debug UART** — TX-only by design intent, must be pre-enabled in `bpconfig.bp`, occupies IO pins that modes may want.
- **HardFault handler** — visual-only (red blink); no register/stack dump, so pair it with RTT or a debugger for root cause.
- **HIL rig** — black-box: verifies terminal/BPIO2 behavior, not internal state; requires a physical device.
- **Host unit tests** — only cover code with no hardware dependencies (currently the SPSC queue and similar pure logic).

---

## Related Documentation

- [rtt_debugging.md](../../hacks/rtt_debugging.md) — Full RTT + OpenOCD walkthrough (source of the shell scripts above)
- [hil_test_rig.md](../../docs/testing/hil_test_rig.md) — Hardware-in-the-loop pytest rig
- [test_fixture_pipeline.md](../../docs/testing/test_fixture_pipeline.md) — Build → flash → test pipeline design
- [testing_guide.md](../../docs/testing/testing_guide.md) — Host-side unit testing
- [build_system_guide.md](build_system_guide.md) — Build targets and output files (`.elf`/`.uf2`/`.bin`)
- Source: `src/debug_rtt.h`, `src/debug_rtt.c`, `src/debug_uart.c`, `src/usb_rx.c`, `src/pirate/hardfault.c`, `src/commands/global/cmd_mcu.c`, [`src/lib/rtt/`](../../src/lib/rtt/README.md) (SEGGER RTT library)
