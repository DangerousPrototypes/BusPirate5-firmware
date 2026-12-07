# Adding Support for a New Board or Hardware Revision

> A step-by-step guide to adding a new board variant / hardware revision (e.g. `bus_pirate_X_revY`) to the Bus Pirate 5/6/7 firmware.  
> Reference implementation: `src/platform/bpi6-rev2.h` / `src/platform/bpi6-rev2.c` plus the `bus_pirate6` target in `src/CMakeLists.txt`

---

## Overview

A "board" in this firmware is not a single file — it is a set of coordinated artifacts across four layers. Every existing target (`bus_pirate5_rev8`, `bus_pirate5_rev10`, `bus_pirate5_xl`, `bus_pirate6`) provides all of them:

| Layer | File(s) | Purpose |
|-------|---------|---------|
| **Pico SDK board header** | `src/boards/buspirateN.h` | MCU variant, flash size, boot stage — consumed by the SDK via `PICO_BOARD` |
| **Platform header** | `src/platform/bpiX-revY.h` | Pin maps, ADC mux, LCD size, colors, hardware version strings |
| **Platform init source** | `src/platform/bpiX-revY.c` | Pin label arrays, BIO→GPIO mapping tables, ADC storage arrays |
| **Platform cascade** | `src/pirate.h` | Selects the platform header from `BP_VER`/`BP_REV` and sets `BP_HW_*` capability flags |
| **CMake target** | `src/CMakeLists.txt` | `add_executable()` + `target_compile_definitions()` setting `BP_VER`, `BP_REV`, `BP_FIRMWARE_HASH` |
| **Splash image** | `src/display/robot*x16.h` | Boot splash, referenced by `BP_SPLASH_FILE` and the target source list |

The dispatch chain at compile time:

```
cmake -DBP_PICO_PLATFORM=...  →  PICO_PLATFORM + PICO_BOARD (top-level CMakeLists.txt)
target_compile_definitions(... BP_VER=.. BP_REV=..)  →  src/pirate.h cascade
pirate.h  →  #include "platform/bpiX-revY.h"  +  #define BP_HW_* flags
drivers (psu.c, lcd.c, storage.c, pullup.c, ...)  →  #if BP_HW_* conditional code
```

High-level architecture background lives in [board_abstraction_guide.md](../../docs/architecture/board_abstraction_guide.md) — read it first; this guide is the hands-on checklist.

---

## Step 1: Create the Pico SDK Board Header

Create `src/boards/buspirateN.h`. The top-level `CMakeLists.txt` registers this directory with the SDK:

```cmake
# Add my_pico_w.h
set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/src/boards )
# Add my_pico_w.cmake
set(PICO_BOARD_CMAKE_DIRS ${CMAKE_CURRENT_LIST_DIR}/src/boards )
```

Copy the closest existing header and adjust. [`src/boards/buspirate6.h`](../../src/boards/buspirate6.h) (RP2350B) defines:

```c
// pico_cmake_set PICO_PLATFORM=rp2350
#define BUSPIRATE6_2350B          // for board detection

// --- RP2350 VARIANT ---
#define PICO_RP2350B 1

// --- FLASH ---
#define PICO_BOOT_STAGE2_CHOOSE_W25Q080 1

#ifndef PICO_FLASH_SPI_CLKDIV
#define PICO_FLASH_SPI_CLKDIV 2
#endif

#ifndef PICO_FLASH_SIZE_BYTES
#define PICO_FLASH_SIZE_BYTES (16 * 1024 * 1024)
#endif
```

[`src/boards/buspirate5.h`](../../src/boards/buspirate5.h) is the RP2040 equivalent (`BUSPIRATE5_RP2040`, no `PICO_RP2350B`). Keep the file preprocessor-only — it is also included by assembler (see the warning comment in the existing headers).

**Important:** `PICO_BOARD` is selected per *build directory*, not per target, in the top-level `CMakeLists.txt`:

```cmake
if(${BP_PICO_PLATFORM} MATCHES "rp2350")
    set(PICO_PLATFORM "rp2350") #compile for 5XL and 6 
    set(PICO_BOARD buspirate6)   
else()
    set(PICO_PLATFORM "rp2040") #compile for 5 rev8 and 5 rev10
    set(PICO_BOARD buspirate5)
endif()
```

All RP2350 targets currently share `buspirate6` as the SDK board (even `bus_pirate5_xl`, despite `buspirate5xl.h` existing). If your new board needs its own SDK board header, add a branch here or confirm an existing header is compatible (same MCU package variant and flash).

Linker scripts also live in `src/boards/` (`memmap_default_rp2040.ld`, `memmap_default_rp2350.ld`, `memmap_psram_rp2350.ld`) and are applied per platform in the `foreach(revision ${revisions})` loop of `src/CMakeLists.txt` — you normally don't need a new one.

---

## Step 2: Create the Platform Header

Create `src/platform/bpiX-revY.h`. Copy the closest relative — `bpi5-rev10.h` for 595-shift-register boards (RP2040), `bpi6-rev2.h` for direct-MCU-pin boards (RP2350B) — and change every pin number to match your schematic.

All platform headers are wrapped in `#ifndef BP_HARDWARE_VERSION ... #endif` (the version string doubles as the include guard). Mandatory content, in the order used by `bpi6-rev2.h`:

### Identity strings

```c
#define BP_SPLASH_FILE "display/robot6x16.h"

#define BP_HARDWARE_VERSION "Bus Pirate 6"
#define BP_HARDWARE_VERSION_MAJOR 6
#define BP_HARDWARE_VERSION_REVISION 2
#define BP_HARDWARE_MCU "RP2350B"
#define BP_HARDWARE_RAM "512KB"
#define BP_HARDWARE_FLASH "128Mbit"
#define BP_HARDWARE_PULLUP_VALUE "10K ohms"

#define BP_OTP_PRODUCT_VERSION_STRING "6 REV2"   // RP2350 boards only (bpi6-rev2.h, bpi5xl-rev0.h)
```

### Terminal & LCD config

- 24-bit terminal colors: `BP_COLOR_RED` … `BP_COLOR_FULLWHITE`
- ANSI string colors: `BP_COLOR_PROMPT_TEXT`, `BP_COLOR_256_PROMPT_TEXT`, etc.
- `BP_LCD_WIDTH 240`, `BP_LCD_HEIGHT 320`, `BP_LCD_COLOR_*` (5-6-5 RGB), `BP_LCD_REFRESH_RATE_MS -500`

### Pin architecture (the part that actually changes per board)

```c
#define BP_VOUT 0
#define BP_GND 9
#define HW_PINS 10

// Buffer Direction Defines
#define BUFDIR0 0
...
// Buffer IO defines
#define BUFIO0 8
...
enum _bp_bio_pins{ BIO0, ... BIO7, BIO_MAX_PINS };
extern const uint8_t bio2bufiopin[8];
extern const uint8_t bio2bufdirpin[8];
```

Then the peripheral pin assignments. Compare `bpi5-rev10.h` (RP2040) with `bpi6-rev2.h` (RP2350B) to see exactly what must be defined and what differs:

| Define | bpi5-rev10.h (RP2040) | bpi6-rev2.h (RP2350B) |
|--------|----------------------|----------------------|
| `BP_SPI_PORT` / `BP_SPI_CDI/CLK/CDO` | `spi0` / 16, 18, 19 | `spi0` / 32, 34, 35 |
| `FLASH_STORAGE_CS` (NAND) | 26 | 31 |
| `DISPLAY_CS` / `DISPLAY_DP` | 25 / 24 | 29 / 28 |
| `DISPLAY_BACKLIGHT` / `DISPLAY_RESET` | 595 shift-reg bits `(1u<<5)` / `(1u<<6)` | direct GPIO 33 / 30 |
| `PULLUP_EN` | 595 bit `(1u<<7)` | GPIO 42 |
| `RGB_CDO` / `RGB_LEN` | 17 / 18 | 36 / 18 |
| `PSU_PWM_CURRENT_ADJ` / `PSU_PWM_VREG_ADJ` | 22 / 23 | 45 / 44 |
| `CURRENT_EN` / `CURRENT_RESET` / `CURRENT_EN_OVERRIDE` | 595 bits 9 / 11 / 13 | GPIO 18 / 17 / 16 |
| `LA_BPIO0` (logic analyzer base) | 8 | 20 (+ `LA_BPIO1`–`LA_BPIO7` for the look-behind buffer) |
| `AMUX_OUT` / `AMUX_OUT_ADC` | 28 / `(AMUX_OUT - 26)` | 46 / 6 |
| `CURRENT_SENSE` / `CURRENT_SENSE_ADC` | 29 / `(CURRENT_SENSE - 26)` | 47 / 7 |
| `EXT1` (front button) | 27 | 43 |
| `AMUX_S0`–`AMUX_S3` | 595 bits 1–4 | GPIO 38–41 |
| `SHIFT_EN` / `SHIFT_LATCH` / `SHIFT_REG_COUNT` | 21 / 20 / 2 | absent (no IO expander) |

### ADC mux map, debug UART, storage block size

Keep `enum adc_mux` (ends with `HW_ADC_MUX_COUNT`), `HW_ADC_MUX_GND 15`, `bufio2amux(x)`, `HW_ADC_CURRENT_SENSE`, `HW_ADC_COUNT`, the `extern` ADC arrays, the `hw_pin_voltage_ordered[]` / `hw_pin_avgsum_voltage_ordered[]` static arrays, the `hw_adc_to_volts_x2/x1` macros, `BP_DEBUG_UART_0/1` plus TX/RX pins, and `BP_FLASH_DISK_BLOCK_SIZE 2048`. Reorder the mux enum only if your analog mux is wired differently.

---

## Step 3: Create the Platform Init Source

Create `src/platform/bpiX-revY.c`. It is small (~58 lines in `bpi6-rev2.c`) and defines the storage backing the `extern`s from the header:

```c
uint16_t hw_adc_raw[HW_ADC_COUNT];
uint32_t hw_adc_voltage[HW_ADC_COUNT];
uint32_t hw_adc_avgsum_voltage[HW_ADC_COUNT];

const uint8_t bio2bufiopin[] = { BUFIO0, ... BUFIO7 };
const uint8_t bio2bufdirpin[] = { BUFDIR0, ... BUFDIR7 };

// Pin names for terminal and LCD display, in order
const char hw_pin_label_ordered[][5] = {
    "Vout", "IO0", "IO1", "IO2", "IO3", "IO4", "IO5", "IO6", "IO7", "GND" };

// name text and background color for the terminal
const uint32_t hw_pin_label_ordered_color[][2] = {
    {BP_COLOR_FULLBLACK, BP_COLOR_RED},
    ...
    {BP_COLOR_FULLWHITE, BP_COLOR_FULLBLACK}};
```

Pin labels are fixed max-4-char ASCII strings (not run through the `T_*` translation system — the LCD font and terminal column layout depend on them). Rev-specific init beyond these tables lives in shared drivers behind `BP_HW_*` flags (see Step 4), not in this file.

---

## Step 4: Add the Platform Cascade Branch in `src/pirate.h`

`src/pirate.h` maps `BP_VER`/`BP_REV` to a platform header and hardware capability flags. Add your `#elif` branch:

```c
#ifndef BP_REV
    #error "No /platform/ file included in pirate.h"
#else
    #if BP_VER == 5
        #if BP_REV == 8
            #include "platform/bpi5-rev8.h"
            #define BP_HW_STORAGE_TFCARD 1
            #define BP_HW_PSU_PWM_IO_BUG 1
        #elif BP_REV == 10
            #include "platform/bpi5-rev10.h"
            #define BP_HW_STORAGE_NAND 1
        #else
            #error "Unknown platform version in pirate.h"
        #endif
        #define BP_HW_IOEXP_595 1
        #define RPI_PLATFORM RP2040
        #define BP_HW_PSU_PWM 1
    #elif BP_VER == 6
        #include "platform/bpi6-rev2.h"  
        #define RPI_PLATFORM RP2350
        #define BP_HW_STORAGE_NAND 1
        #define BP_HW_IOEXP_NONE 1
        #define BP_HW_FALA_BUFFER 1
        #define BP_HW_PSU_PWM 1
        #define BP_HW_RP2350_E9_BUG 1
    ...
#endif
```

Pick the flag set matching your hardware. Every flag is consumed by real driver code:

| Flag | Meaning | Consumed by |
|------|---------|-------------|
| `BP_HW_STORAGE_NAND` / `BP_HW_STORAGE_TFCARD` | NAND flash vs TF card storage | `src/pirate/storage.c`, `src/fatfs/diskio.c`, `src/pirate.c` |
| `BP_HW_IOEXP_595` / `BP_HW_IOEXP_NONE` / `BP_HW_IOEXP_I2C` | How backlight/pullups/PSU-enable are driven | `src/pirate/lcd.c`, `src/pirate/psu.c`, `src/pirate/amux.c`, `src/pirate.c` |
| `BP_HW_PSU_PWM` / `BP_HW_PSU_DAC` | PSU voltage control via PWM pins or DAC (BP7) | `src/pirate/psu.c` |
| `BP_HW_PSU_PWM_IO_BUG` | Rev8 PWM/IO conflict workaround | `src/commands/global/pwm.c`, `src/commands/global/freq.c` |
| `BP_HW_PULLX` | Programmable pull-up/pull-down resistors (BP7) | `src/pirate/pullup.c`, `src/commands/global/p_pullups.c`, `src/binmode/bpio.c` |
| `BP_HW_FALA_BUFFER` | Follow-along logic analyzer look-behind buffer | `src/binmode/falaio.c`, `src/commands/global/cmd_selftest.c` |
| `BP_HW_RP2350_E9_BUG` | RP2350 erratum E9 workaround | `src/lib/picorvd/picoswio.c` |
| `RPI_PLATFORM` | `RP2040` or `RP2350` (constants defined in `pirate.h`) | platform-conditional code throughout |

Also check the RGB PIO assignment near the bottom of `pirate.h` — BP6 moved the LED state machine to `pio2`:

```c
#if BP_VER == 6
#define PIO_RGB_LED_PIO pio2
#define PIO_RGB_LED_SM 0
#else
#define PIO_RGB_LED_PIO pio0
#define PIO_RGB_LED_SM 1
#endif
```

`BP_USE_*` mode-enable flags (`BP_USE_HW1WIRE`, `BP_USE_HWI2C`, `BP_USE_HWSPI`, …) in `pirate.h` are global, not per-board — all boards compile the same mode set. USB `USB_VID`/`USB_PID`/`USB_PRODUCT` are likewise shared in `pirate.h`; boards are distinguished at runtime by `BP_HARDWARE_VERSION`, not by USB PID.

---

## Step 5: Register the CMake Target

In `src/CMakeLists.txt`, targets are declared inside an `if(${PICO_PLATFORM} MATCHES "rp2350") ... else() ...` split. Add your target to the correct branch **and** to the `revisions` list of that branch (the list drives PIO header generation, linker script selection, linking, and extra outputs in the `foreach(revision ${revisions})` loop):

```cmake
set(revisions
        bus_pirate5_xl  
        bus_pirate6
)   
```

Model your `add_executable()` on `bus_pirate6`:

```cmake
add_executable(bus_pirate6
        ${buspirate_common}
        ${buspirate_nandflash}
        ${buspirate_rtt}
        ${rp2350_common}
        platform/bpi6-rev2.h
        platform/bpi6-rev2.c
        display/robot6x16.h
        )
target_compile_definitions(bus_pirate6 PUBLIC BP_VER=6) 
target_compile_definitions(bus_pirate6 PUBLIC BP_REV=10) 
target_compile_definitions(bus_pirate6 PUBLIC BP_FIRMWARE_HASH="${BP_FIRMWARE_HASH}") 
```

Source-list building blocks (all defined earlier in `src/CMakeLists.txt`):

| Variable / file | Include when |
|-----------------|--------------|
| `${buspirate_common}` | Always — all shared firmware sources |
| `${buspirate_nandflash}` | Board has NAND storage (`BP_HW_STORAGE_NAND`) — dhara FTL + SPI NAND driver |
| `fatfs/tf_card.c` + `fatfs/tf_card.h` | Board has TF card instead (see `bus_pirate5_rev8`) |
| `${buspirate_rtt}` | Always — SEGGER RTT debug |
| `${rp2350_common}` | RP2350 targets only (`commands/global/otpdump.c/h`) |
| `pirate/shift.h` + `pirate/shift.c` | Board has 74HC595 IO expander (`BP_HW_IOEXP_595`) — present for rev8/rev10/5XL, absent for BP6 |
| `display/robotNx16.h` | Splash image matching `BP_SPLASH_FILE` |
| `platform/bpiX-revY.h/.c` | Your new platform files |

`BP_FIRMWARE_HASH` comes from the top-level `CMakeLists.txt` (`-DGIT_COMMIT_HASH=...` on the configure line, else `"unknown"`); `pirate.h` falls back to `"unknown"` if the define is missing.

If `LEGACY_ANSI_COLOURS_ENABLED`, also add your target to the `target_link_libraries(... lib_ansi_colours)` block at the bottom of `src/CMakeLists.txt` — it lists targets explicitly per platform.

---

## Step 6: Splash Screen

Each platform header names its splash via `BP_SPLASH_FILE`. Existing images in `src/display/`:

| File | Used by |
|------|---------|
| `display/robot5x16.h` | BP5 rev8/rev9/rev10 |
| `display/robot5xx16.h` | BP5 XL |
| `display/robot6x16.h` | BP6 and BP7 |

Reuse one, or generate a new header from a `.bmp` with `src/display/image.py`, then reference it in both `BP_SPLASH_FILE` and the target's `add_executable()` source list.

---

## Step 7: Build & Verify

Configure for the correct MCU platform, then build only your target:

```bash
# RP2040 board
cmake -S . -B build_rp2040 -DPICO_SDK_FETCH_FROM_GIT=TRUE
cmake --build ./build_rp2040 --parallel --target bus_pirate_X_revY

# RP2350 board
cmake -S . -B build_rp2350 -DPICO_SDK_FETCH_FROM_GIT=TRUE -DBP_PICO_PLATFORM=rp2350
cmake --build ./build_rp2350 --parallel --target bus_pirate_X_revY
```

Output: `bus_pirate_X_revY.elf` / `.uf2` / `.bin` in the build directory (plus a `.map` from the `LINKER:-Map=` option). Flash the `.uf2` via BOOTSEL drag-and-drop, then on hardware run the `~` self-test (`src/commands/global/cmd_selftest.c`) — it exercises storage, FALA buffer, PSU, and pin paths per `BP_HW_*` flag.

---

## Common Pitfalls

1. **Non-numeric `BP_VER` tokens compare equal.** `bus_pirate5_xl` uses `BP_VER=XL5`; in `#if BP_VER == XL5` both undefined-identifier tokens evaluate to `0`, so the comparison works — but a *second* non-numeric token (e.g. `BP_VER=XL6`) would also evaluate to `0` and silently match the `XL5` branch. Prefer numeric `BP_VER` values for new boards.
2. **Platform/target mismatch builds nothing.** Targets only exist in the branch matching `PICO_PLATFORM`; asking an RP2040-configured build dir for an RP2350 target fails with "unknown target". Reconfigure with/without `-DBP_PICO_PLATFORM=rp2350`.
3. **Forgetting the `revisions` list.** `add_executable()` alone is not enough — without the `set(revisions ...)` entry the target gets no PIO headers, no linker script, no `${stdlibs}` link, and no `.uf2`.
4. **Missing `#else` / `#error` coverage.** The cascade in `pirate.h` ends unknown combinations with `#error "Unknown platform version in pirate.h"`. If you add `BP_REV=11` under `BP_VER == 5` but typo the CMake define, you'll hit this error — it points at the cascade, not at CMake.
5. **Header guard is `BP_HARDWARE_VERSION`.** Platform headers use `#ifndef BP_HARDWARE_VERSION` as the include guard; if you forget to define `BP_HARDWARE_VERSION` inside, the guard never closes and other headers break.
6. **595-bit vs GPIO defines share names.** `PULLUP_EN`, `CURRENT_EN`, `DISPLAY_RESET` etc. are *shift-register bit masks* (`(1u<<n)`) on `BP_HW_IOEXP_595` boards but *GPIO numbers* on `BP_HW_IOEXP_NONE` boards. The flag you set in `pirate.h` must match how your header defines them, or `psu.c`/`lcd.c` will toggle the wrong pins.
7. **`PICO_BOARD` is per build dir.** All RP2350 targets currently build against `src/boards/buspirate6.h` (set in the top-level `CMakeLists.txt`). A new RP2350 board with a different flash part or package needs its own branch there.
8. **Pin labels are not translated.** `hw_pin_label_ordered[][5]` in the platform `.c` holds fixed ASCII names (max 4 chars + NUL); don't route them through the `T_*` translation system.

---

## Checklist

- [ ] Create `src/boards/buspirateN.h` (or confirm an existing SDK board header fits) — preprocessor-only
- [ ] Create `src/platform/bpiX-revY.h` — version strings, colors, LCD size, all pin defines, ADC mux enum, `BP_SPLASH_FILE`
- [ ] Create `src/platform/bpiX-revY.c` — `bio2bufiopin[]`, `bio2bufdirpin[]`, `hw_pin_label_ordered[]`, colors, ADC arrays
- [ ] Add `#elif` branch in `src/pirate.h` with `RPI_PLATFORM` + correct `BP_HW_*` flags
- [ ] Add `BP_OTP_PRODUCT_VERSION_STRING` for RP2350 boards (see `bpi6-rev2.h`)
- [ ] Add target to `src/CMakeLists.txt`: `add_executable()`, `BP_VER`/`BP_REV`/`BP_FIRMWARE_HASH` defines, `revisions` list, `lib_ansi_colours` block
- [ ] Pick storage sources: `${buspirate_nandflash}` or `fatfs/tf_card.c`; add `pirate/shift.c` only for 595 boards
- [ ] Configure + build with the matching `BP_PICO_PLATFORM`, verify `.uf2` output
- [ ] Flash and run `~` self-test on hardware

---

## Related Documentation

- [Board Abstraction Guide](../../docs/architecture/board_abstraction_guide.md) — architecture rationale for the header cascade and `BP_HW_*` flags
- [build_system_guide.md](build_system_guide.md) — platform selection, build targets, Docker environment
- [bio_pin_guide.md](bio_pin_guide.md) — how BIO pins and buffers work at runtime
- Source: [`src/pirate.h`](../../src/pirate.h), [`src/CMakeLists.txt`](../../src/CMakeLists.txt), [`CMakeLists.txt`](../../CMakeLists.txt)
- Reference platform pair: [`src/platform/bpi6-rev2.h`](../../src/platform/bpi6-rev2.h), [`src/platform/bpi6-rev2.c`](../../src/platform/bpi6-rev2.c)
- Reference SDK board headers: [`src/boards/buspirate5.h`](../../src/boards/buspirate5.h), [`src/boards/buspirate6.h`](../../src/boards/buspirate6.h)
