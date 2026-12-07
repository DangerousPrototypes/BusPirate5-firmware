# Writing and Integrating PIO Programs

> A step-by-step guide to writing RP2040/RP2350 PIO (Programmable I/O) programs and wiring them into Bus Pirate 5/6/7 firmware.
> Reference implementation: `src/pirate/ws2812.pio` + `src/mode/hwled.c` (mode-level) and `src/pirate/hw1wire.pio` + `src/pirate/hw1wire_pio.c` (driver-level)

---

## Overview

PIO is the RP2040/RP2350 programmable state-machine peripheral. Nearly every Bus Pirate protocol mode is implemented as a PIO program: 1-Wire, I2C, UART, 2-Wire, 3-Wire, infrared, I2S, LED drivers, the logic analyzer, and several sniffers.

### PIO Resource Allocation Convention

The firmware statically partitions PIO blocks instead of using the SDK's dynamic claiming. The convention lives in [`src/pirate.h`](../../src/pirate.h):

```c
#if BP_VER == 6
#define PIO_RGB_LED_PIO pio2
#define PIO_RGB_LED_SM 0
#else
#define PIO_RGB_LED_PIO pio0
#define PIO_RGB_LED_SM 1
#endif

#define PIO_LOGIC_ANALYZER_PIO pio0
#define PIO_LOGIC_ANALYZER_SM 0

#define PIO_MODE_PIO pio1
// all SM reserved for mode
```

| PIO | SM | Owner | Notes |
|-----|----|-------|-------|
| `pio0` | 0 | Logic analyzer | Also used by PS/2 and USB sniffer modes |
| `pio0` | 1 | RGB LEDs (BP5/5XL) | `pio2` SM 0 on BP6 (RP2350 only has `pio2`) |
| `pio1` | 0–3 | **Current protocol mode** | Use `PIO_MODE_PIO` for new mode PIO code |
| `pio2` | 0 | RGB LEDs (BP6) | RP2350 only; `NUM_PIOS == 3` |

**Rule:** a protocol mode should load its programs into `PIO_MODE_PIO` (pio1) and use SM 0 upward. All four SMs of pio1 are reserved for the active mode, so modes don't need to negotiate — but they **must** remove their programs on cleanup because modes share the same 32-instruction memory sequentially.

### Shared Helper: `struct _pio_config`

Every PIO user keeps its PIO/SM/offset/program handle in the project-wide struct from [`src/pio_config.h`](../../src/pio_config.h):

```c
struct _pio_config {
    PIO pio;
    uint sm;
    uint offset;
    const struct pio_program* program;
};
```

The same header provides two idle-detection helpers used across modes (correct TX-stall detection order matters):

```c
static inline bool pio_sm_check_idle (PIO pio, int sm);
static inline bool pio_sm_wait_idle (PIO pio, int sm, uint32_t timeout);
```

---

## Step 1: Create the `.pio` File

Place the file next to its driver: `src/pirate/` for shared drivers, `src/mode/` for mode-only programs, `src/commands/<mode>/` for command-local programs (e.g. `src/commands/uart/glitch.pio`).

A `.pio` file in this repo has two parts: the assembly program(s) and a `% c-sdk { ... %}` block containing the C init helper. From `src/pirate/ws2812.pio`:

```pio
.pio_version 0 // only requires PIO version 0
.program ws2812
.side_set 1

.define public T1 2
.define public T2 5
.define public T3 3

.wrap_target
bitloop:
    out x, 1       side 0 [T3 - 1]
    jmp !x do_zero side 1 [T1 - 1]
do_one:
    jmp  bitloop   side 1 [T2 - 1]
do_zero:
    nop            side 0 [T2 - 1]
.wrap

% c-sdk {
#include "hardware/clocks.h"

static inline void ws2812_program_init(PIO pio, uint sm, uint offset, uint pin, float freq, bool rgbw) {
    pio_gpio_init(pio, pin);
    pio_sm_set_consecutive_pindirs(pio, sm, pin, 1, true);

    pio_sm_config c = ws2812_program_get_default_config(offset);
    sm_config_set_sideset_pin_base(&c, pin);
    sm_config_set_out_shift(&c, false, true, rgbw ? 32 : 24);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);

    int cycles_per_bit = ws2812_T1 + ws2812_T2 + ws2812_T3;
    float div = clock_get_hz(clk_sys) / (freq * cycles_per_bit);
    sm_config_set_clkdiv(&c, div);

    pio_sm_init(pio, sm, offset, &c);
    pio_sm_set_enabled(pio, sm, true);
}
%}
```

Conventions visible in the codebase:

- One file may hold several `.program` blocks (e.g. `src/binmode/logicanalyzer.pio` has no/high/low trigger variants; `src/pirate/hwi2c.pio` has clock-stretch and non-stretch variants).
- `public` labels become `<program>_offset_<label>` constants in the generated header — `src/pirate/hw1wire_pio.c` polls `offset + onewire_offset_waiting` against `pio_sm_get_pc()` to detect completion.
- The init helper in `% c-sdk {}` takes `(PIO pio, uint sm, uint offset, <pins...>, <timing>)` and does all `sm_config_*` calls, pin muxing (`pio_gpio_init`), and `pio_sm_init`.
- Keep programs small: the 1-Wire master fits in 11 instructions; each PIO block only has 32 instruction slots shared by all programs loaded into it.
- Include the upstream copyright header (most `.pio` files here are BSD-3-Clause derivatives of SDK examples).

### Buffered I/O Pins

Bus Pirate pins go through direction-controlled level shifters (see [bio_pin_guide.md](bio_pin_guide.md)). A PIO program that must switch direction drives the **buffer direction pin**, not the data pin. `src/pirate/hw1wire.pio` side-sets the direction pin and reads the data pin:

```c
sm_config_set_in_pins(&c, pin);        // BUFIO data pin (input)
sm_config_set_sideset_pins(&c, dir);   // BUFDIR direction pin (output)
```

Callers pass both via the platform lookup tables, as in `src/mode/hw1wire.c`:

```c
onewire_init(bio2bufiopin[M_OW_OWD], bio2bufdirpin[M_OW_OWD]);
```

---

## Step 2: Register the File in CMake

Add one line to the `foreach(revision ${revisions})` block in [`src/CMakeLists.txt`](../../src/CMakeLists.txt) (around line 814):

```cmake
foreach(revision ${revisions})
        ADD_DEPENDENCIES (${revision} timestamp)
        pico_generate_pio_header(${revision} ${CMAKE_CURRENT_LIST_DIR}/pirate/ws2812.pio)
        pico_generate_pio_header(${revision} ${CMAKE_CURRENT_LIST_DIR}/pirate/hw1wire.pio)
        ...
        pico_generate_pio_header(${revision} ${CMAKE_CURRENT_LIST_DIR}/mode/i2s_in.pio)
```

`pico_generate_pio_header` runs `pioasm` at build time and produces `<name>.pio.h` in the build tree, automatically added to the include path.

---

## Step 3: Include the Generated Header

Include the generated header by bare filename, plus `pio_config.h` and `hardware/pio.h`:

```c
#include "hardware/pio.h"
#include "pio_config.h"
#include "hw1wire.pio.h"       // generated from src/pirate/hw1wire.pio

static struct _pio_config pio_config;
```

The generated header contains: the program struct (`extern const struct pio_program ws2812_program`), `<name>_program_get_default_config()`, `.define public` constants (`ws2812_T1`), `public` label offsets (`onewire_offset_waiting`), and your `% c-sdk {}` helper.

---

## Step 4: Load the Program and Start the SM (Mode Setup)

Standard pattern from `src/mode/hwled.c` (`ws2812_setup_exc`), called from the mode's `setup_exc`:

```c
static uint32_t ws2812_setup_exc(void) {
    pio_config.pio = PIO_MODE_PIO;
    pio_config.sm = 0;
    system_bio_update_purpose_and_label(true, M_LED_SDO, BP_PIN_MODE, pin_labels[0]);
    hwled_mode_config.baudrate = 800000;
    bio_buf_output(M_LED_SDO);
    pio_config.program = &ws2812_program;
    pio_config.offset = pio_add_program(pio_config.pio, pio_config.program);
#ifdef BP_PIO_SHOW_ASSIGNMENT
    printf("PIO: pio=%d, sm=%d, offset=%d\r\n", PIO_NUM(pio_config.pio), pio_config.sm, pio_config.offset);
#endif
    ws2812_program_init(pio_config.pio, pio_config.sm, pio_config.offset,
                        bio2bufiopin[M_LED_SDO], (float)hwled_mode_config.baudrate, false);
    system_config.num_bits = 24;
    return 1;
}
```

Sequence:

1. Assign `pio_config.pio = PIO_MODE_PIO;` and an SM number (0 up).
2. Claim BIO pins and set buffer direction (`bio_buf_output`, `system_bio_update_purpose_and_label`) — see [bio_pin_guide.md](bio_pin_guide.md).
3. `pio_add_program()` to load instructions; store the returned offset.
4. Call the `% c-sdk {}` init helper with real GPIO numbers from `bio2bufiopin[]` / `bio2bufdirpin[]`.
5. Enable the SM (many init helpers call `pio_sm_set_enabled(pio, sm, true)` themselves; `hw1wire_pio.c` does it explicitly after setting FIFO thresholds).

Uncomment `#define BP_PIO_SHOW_ASSIGNMENT` in `src/pirate.h` to print PIO/SM/offset assignments at runtime while debugging.

**Check the return value when the PIO is shared.** `pio_add_program()` returns a negative error if instruction memory is full. The logic analyzer (which shares pio0 with other subsystems) guards this in `src/binmode/logicanalyzer.c`:

```c
int offset = pio_add_program(pio_config.pio, pio_config.program);
if (offset < 0) {
    printf("Logic analyzer: no free PIO program space\r\n");
    pio_config.program = 0;
    irq_handler_installed = false;
    return 0;
}
pio_config.offset = (uint)offset;
```

**Claim the SM if others may dynamically allocate on your PIO.** `src/pirate/rgb.c` does this because some tools call `pio_claim_free_sm_and_add_program_for_gpio_range()`:

```c
// Claim the state machine so pio_claim_free_sm_and_add_program_for_gpio_range()
// (SPI sniffer, picorvd, ...) cannot hand it out to another driver.
pio_sm_claim(pio_config.pio, pio_config.sm);
```

---

## Step 5: Exchange Data at Runtime

FIFO access uses the stored handles:

```c
// TX: blocking write (onewire_library.c)
pio_sm_put_blocking(ow.pio, ow.sm, (uint32_t)data);
// RX: blocking read, left-shifted-in data lands in high bits
return (uint8_t)(pio_sm_get_blocking(ow.pio, ow.sm) >> 24);
// Execute an encoded instruction (bus reset jump)
pio_sm_exec_wait_blocking(ow.pio, ow.sm, ow.jmp_reset);
```

To wait for the SM to drain its TX FIFO and stall (e.g. before timing-sensitive resets), use the shared helper, as `hwled_wait_idle()` does:

```c
void hwled_wait_idle(void) {
    if(!pio_sm_wait_idle(pio_config.pio, pio_config.sm, 0xffffff)){
        printf("Timeout, error!");
    }
}
```

### DMA Pairing (Optional)

For continuous streams, pair the SM FIFO with DMA using `pio_get_dreq()`. TX example from `src/pirate/rgb.c`:

```c
rgb_dma.config = dma_channel_get_default_config(rgb_dma.chan);
channel_config_set_transfer_data_size(&rgb_dma.config, DMA_SIZE_32);
channel_config_set_read_increment(&rgb_dma.config, true);
channel_config_set_write_increment(&rgb_dma.config, false);
channel_config_set_dreq(&rgb_dma.config, pio_get_dreq(pio_config.pio, pio_config.sm, true));
dma_channel_configure(rgb_dma.chan, &rgb_dma.config,
                      &pio_config.pio->txf[pio_config.sm], rgb_dma.buffer, COUNT_OF_PIXELS, false);
```

RX direction (`pio_get_dreq(..., false)`, read from `&pio_config.pio->rxf[pio_config.sm]`) plus a chained control channel for ring-buffer capture is in `restart_dma()` in [`src/binmode/logicanalyzer.c`](../../src/binmode/logicanalyzer.c). Note its RP2350-E5 errata workaround: clear the `EN` bit on both chained channels **before** `dma_channel_abort()`, or the chain can re-trigger mid-abort and hard-hang.

---

## Step 6: Cleanup on Mode Stop

Every program loaded in `setup_exc` must be removed in the mode's `cleanup`, or instruction memory leaks and the next mode's `pio_add_program()` eventually fails. Pattern from `src/pirate/hwi2c_pio.c` and `src/mode/hwled.c` / `src/mode/hw1wire.c`:

```c
void pio_i2c_cleanup(void) {
    pio_sm_set_enabled(pio_config.pio, pio_config.sm, false);
    pio_remove_program(pio_config.pio, pio_config.program, pio_config.offset);
}
```

```c
void hw1wire_cleanup(void) {
    onewire_cleanup();   // disables SM, pio_remove_program()
    ow_cleanup();
    bio_init();          // all BIO pins back to safe Hi-Z input
    system_bio_update_purpose_and_label(false, M_OW_OWD, BP_PIN_MODE, 0);
}
```

Order: **disable SM → remove program → `bio_init()` → release pin labels**. If you claimed a DMA channel, `dma_channel_cleanup()` + `dma_channel_unclaim()` it too (see `logic_analyzer_cleanup()`). Modes that reload programs per-operation (logic analyzer) set `pio_config.program = 0` after removal and check it before removing again.

---

## RP2040 vs RP2350 Differences

| Aspect | RP2040 (BP5) | RP2350 (BP5XL/6/7) |
|--------|--------------|---------------------|
| PIO blocks | 2 (`pio0`, `pio1`) | 3 (`pio0`–`pio2`), `NUM_PIOS == 3` |
| GPIO count | 30 | Up to 48 (RP2350B on BP6: `RGB_CDO` is GPIO **36**) |
| GPIO > 31 access | n/a | PIO sees a 32-pin window; move it with `pio_set_gpio_base()` |

A PIO block can only address 32 consecutive GPIOs. On BP6 the onboard LEDs sit on GPIO 36, so `rgb_init()` in [`src/pirate/rgb.c`](../../src/pirate/rgb.c) shifts pio2's window:

```c
#if (BP_VER == 6)
    gpio_set_function(RGB_CDO, GPIO_FUNC_PIO2);
    pio_set_gpio_base(pio_config.pio, 16);   // pio2 window = GPIO 16..47
#endif
```

In `% c-sdk {}` helpers, guard pin-mask code for wide-GPIO builds with `PICO_PIO_USE_GPIO_BASE`, as `src/mode/i2s_out.pio` does:

```c
#if PICO_PIO_USE_GPIO_BASE
    uint64_t pin_mask = (1ull << data_pin) | (3ull << clock_pin_base);
    pio_sm_set_pindirs_with_mask64(pio, sm, pin_mask, pin_mask);
#else
    uint32_t pin_mask = (1u << data_pin) | (3u << clock_pin_base);
    pio_sm_set_pindirs_with_mask(pio, sm, pin_mask, pin_mask);
#endif
```

Code iterating all PIOs must be `NUM_PIOS`-aware and must not wipe the RGB PIO — see `pio_total_destroy_bp()` in `src/mode/ps2.c`:

```c
for (int pio_index = 0; pio_index < NUM_PIOS; pio_index++) {
    ...
    if (pio == PIO_RGB_LED_PIO) {
        // clearing its instruction memory freezes the LEDs until the next reboot
        continue;
    }
```

---

## Common Pitfalls

| Pitfall | Symptom | Fix |
|---------|---------|-----|
| Forgetting `pio_remove_program()` in cleanup | Later `pio_add_program()` returns negative / `hard_assert` | Mirror every add with a remove; disable the SM first |
| Ignoring `pio_add_program()` return on a shared PIO | SM inited at garbage offset | Check `offset < 0` like `logicanalyzer.c` |
| Using `pio0` for mode code | Conflicts with logic analyzer (SM 0) and BP5 RGB LEDs (SM 1) | Use `PIO_MODE_PIO` (pio1) |
| GPIO ≥ 32 on RP2350 without `pio_set_gpio_base()` | PIO silently drives the wrong pin | Set the GPIO base; use `..._with_mask64` under `PICO_PIO_USE_GPIO_BASE` |
| Changing FIFO thresholds on a running SM | "evil things happen" (per `hw1wire_pio.c`) | Disable, wait for the `public waiting` PC, reconfigure, restart |
| Driving the BUFIO pin instead of BUFDIR | Buffer never turns around; bus stays idle | Side-set `bio2bufdirpin[]`, read `bio2bufiopin[]` |
| Aborting chained DMA on RP2350 | Hard hang in `dma_channel_abort()` (errata RP2350-E5) | Clear `EN` on both channels first (see `restart_dma()`) |
| Unclaimed SM on a dynamically-allocated PIO | Another driver steals your SM | `pio_sm_claim()` like `rgb.c` |

---

## Checklist

- [ ] Create `src/pirate/myprog.pio` (or `src/mode/`, `src/commands/<mode>/`) with program + `% c-sdk {}` init helper
- [ ] Add `pico_generate_pio_header(...)` line to the `foreach(revision ...)` block in `src/CMakeLists.txt`
- [ ] Driver includes `"myprog.pio.h"`, `"pio_config.h"`, declares `static struct _pio_config pio_config;`
- [ ] Setup: `pio_config.pio = PIO_MODE_PIO;` + SM, claim BIO pins, `pio_add_program()`, call init helper
- [ ] Pass real GPIOs via `bio2bufiopin[]` / `bio2bufdirpin[]`
- [ ] Cleanup: disable SM → `pio_remove_program()` → `bio_init()` → release pin labels
- [ ] RP2350: handle `pio_set_gpio_base()` / `PICO_PIO_USE_GPIO_BASE` if any pin may be ≥ 32
- [ ] Build both platforms: `cmake --build ./build_rp2040 ...` and `cmake --build ./build_rp2350 ...`

---

## Related Documentation

- [bio_pin_guide.md](bio_pin_guide.md) — BIO pin claiming, buffer direction, `bio2bufiopin[]`/`bio2bufdirpin[]`
- [new_mode_guide.md](new_mode_guide.md) — Mode `setup_exc`/`cleanup` lifecycle that hosts PIO init/teardown
- [build_system_guide.md](build_system_guide.md) — CMake targets and per-revision build loop
- [dual_core_guide.md](../../docs/architecture/dual_core_guide.md) — Core split (RGB/LCD on core 1)
- Source: [`src/pio_config.h`](../../src/pio_config.h), [`src/pirate.h`](../../src/pirate.h) (PIO allocation), [`src/pirate/ws2812.pio`](../../src/pirate/ws2812.pio), [`src/mode/hwled.c`](../../src/mode/hwled.c), [`src/pirate/hw1wire_pio.c`](../../src/pirate/hw1wire_pio.c), [`src/binmode/logicanalyzer.c`](../../src/binmode/logicanalyzer.c)
