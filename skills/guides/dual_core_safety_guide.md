# Writing Core-Safe Code in Bus Pirate Firmware

> Practical rules for writing code that is safe on the RP2040/RP2350 dual-core split.
> Reference files: [`src/pirate.c`](../../src/pirate.c), [`src/spsc_queue.h`](../../src/spsc_queue.h), [`src/pirate/intercore_helpers.h`](../../src/pirate/intercore_helpers.h), [`src/debug_rtt.h`](../../src/debug_rtt.h)

---

## Overview

Bus Pirate firmware runs on two cores. **Core 0** runs the UI, command
processor, syntax engine, and all protocol mode handlers. **Core 1** services
USB (TinyUSB), drives the LCD refresh timer, and renders Core1 toolbars/RGB.
The two cores communicate only through lock-free queues and a small FIFO
message protocol — they must **never** call into each other's subsystems
directly.

This guide is the distilled *rules* checklist. For the architecture background
(queue internals, memory-barrier theory, data flow), read
[dual_core.md](../references/dual_core.md) first and treat
this file as the "what am I allowed to do" companion.

The single most important rule: **almost all feature/command/mode code you write
runs on Core 0.** Core 1's loop is fixed in `src/pirate.c`; you rarely add code
there. Your job is to touch shared resources correctly from Core 0.

## Related Guides

- [new_toolbar_guide.md](new_toolbar_guide.md) — Core 1 toolbar implementation
- [fullscreen_ui_guide.md](fullscreen_ui_guide.md) — Core 0 terminal UI and lifecycle
- [embedded_memory_guide.md](embedded_memory_guide.md) — storage lifetime and shared buffers
- [usb_communication.md](../references/usb_communication.md) — RX/TX paths and queues

---

## What Runs on Which Core

Verified from `core0_infinite_loop()` and `core1_infinite_loop()` in
[`src/pirate.c`](../../src/pirate.c).

| Subsystem | Core | Source |
|-----------|------|--------|
| Command prompt, linenoise, `ui_process_commands()` | **Core 0** | `core0_infinite_loop()` |
| Syntax compile / run / post | **Core 0** | `ui_process.c` |
| Protocol mode handlers (`protocol_*`, `*_periodic`) | **Core 0** | `core0_infinite_loop()` |
| PSU fuse/Vout polling (`psu_poll_fuse_vout_error`) | **Core 1** | `core1_infinite_loop()` |
| TinyUSB device stack (`tud_task`, CDC RX/TX) | **Core 1** | `core1_infinite_loop()` |
| LCD refresh timer + `display_lcd_update()` | **Core 1** | `lcd_timer_callback`, `core1_infinite_loop()` |
| Toolbar Core1 rendering (`toolbar_core1_service`) | **Core 1** | `core1_infinite_loop()` |
| RGB LED timer (`rgb_irq_enable`) | **Core 1** | ICM-triggered in `core1_infinite_loop()` |
| Frequency measurement update | **Core 1** | `freq_measure_period_irq()` |

> Note: the LCD timer and RGB timer are **repeating timers added from Core 1**
> (`add_repeating_timer_ms`), so their callbacks also fire on Core 1. See
> `lcd_irq_enable()` / `rgb_irq_enable()` in `src/pirate.c` and `src/pirate/rgb.c`.

### Core assertions

The firmware ships runtime guards. Use them in new cross-core code to catch
mistakes early. From [`src/debug_rtt.h`](../../src/debug_rtt.h):

```c
#define BP_ASSERT_CORE0() // hard_assert if get_core_num() != 0 (after init)
#define BP_ASSERT_CORE1() // hard_assert if get_core_num() != 1 (after init)
```

They only *warn* during early boot (before `bp_mark_system_initialized()`), and
hard-fail once the system is fully initialized. Place `BP_ASSERT_CORE0()` at the
top of any function that must only ever run on Core 0 (e.g. it drains `rx_fifo`).

---

## Inter-Core Communication

There are exactly two mechanisms. Pick the right one.

### 1. SPSC byte queues (bulk data: terminal/binmode I/O)

Lock-free single-producer/single-consumer ring buffers in
[`src/spsc_queue.h`](../../src/spsc_queue.h). The named instances:

| Queue | Producer | Consumer |
|-------|----------|----------|
| `rx_fifo` | Core 1 | Core 0 |
| `tx_fifo` | Core 0 | Core 1 |
| `bin_rx_fifo` | Core 1 | Core 0 |
| `bin_tx_fifo` | Core 0 | Core 1 |

### 2. Multicore FIFO messages (control signals: enable/disable LCD, sync)

Small `uint32_t` request/ack messages via `src/pirate/intercore_helpers.h`.
Used by Core 0 to tell Core 1 to pause/resume LCD and RGB updates. Example from
[`src/ui/ui_process.c`](../../src/ui/ui_process.c):

```c
icm_core0_send_message_synchronous(BP_ICM_DISABLE_LCD_UPDATES);
// ... run protocol syntax that uses the shared SPI bus ...
icm_core0_send_message_synchronous(BP_ICM_ENABLE_LCD_UPDATES);
```

> **Warning (from the source).** The header
> [`src/pirate/intercore_helpers.h`](../../src/pirate/intercore_helpers.h)
> documents that the raw multicore FIFO is fragile: some call sites waited for
> "any" response and could continue on the wrong message. Prefer the provided
> `icm_core0_send_message_synchronous()` helper and the defined `BP_ICM_*`
> message IDs — do **not** hand-roll `multicore_fifo_push/pop` for new features.

---

## The SPSC Queue Contract

The queue is lock-free **only** if you obey the single-producer/single-consumer
rule. Breaking it corrupts `head`/`tail`.

| Rule | Why |
|------|-----|
| Exactly **one** core calls the producer API (`try_add`/`add_blocking`) per queue | `head` is "modified only by producer" |
| Exactly **one** core calls the consumer API (`try_remove`/`peek`) per queue | `tail` is "modified only by consumer" |
| Buffer `capacity` **MUST be a power of 2** | Modulo is done with `mask = capacity - 1` |
| Buffers are statically allocated | No `malloc`/`free` on target |
| `level`/`free`/`is_empty`/`is_full` may be **stale** — always retry | Cross-core reads race by design |

The barriers that make this safe are already inside `try_add`/`try_remove`
(`__dmb()` release/acquire pairs). You do **not** add your own barriers when
using the API — just respect the producer/consumer ownership.

### Do not drain `rx_fifo` from Core 1

`rx_fifo` is produced by Core 1 and consumed by Core 0. Draining it from Core 1
(or adding to `tx_fifo` from Core 1) is a documented deadlock risk. The source
enforces this:

```c
// src/pirate.c, tud_cdc_rx_task()
BP_ASSERT_CORE1(); // RX FIFO ... should only be added to from core1 (deadlock risk)

// src/usb_rx.c
BP_ASSERT_CORE0(); // RX FIFO ... should only be drained from core0 (deadlock risk)

// src/usb_tx.c
BP_ASSERT_CORE0(); // tx fifo should only be added to from core 0 (deadlock risk)
```

If you need terminal input inside a Core 0 loop (e.g. a "press q to quit"
command), use the non-blocking helper `rx_fifo_try_get(&ch)` — see the keylogger
loop in [`src/mode/usb.c`](../../src/mode/usb.c) and the toolbar-focus state in
`core0_infinite_loop()`.

### Using the API

```c
// Producer core only:
spsc_queue_try_add(q, byte);        // returns false if full
spsc_queue_add_blocking(q, byte);   // spins until space (use with caution)

// Consumer core only:
spsc_queue_try_remove(q, &byte);    // returns false if empty
spsc_queue_try_peek(q, &byte);      // look without removing
```

Prefer the `try_` variants. `add_blocking` on a full queue spins forever if the
other core is not draining — a classic cross-core hang.

---

## Shared Peripherals: the SPI Bus (LCD + onboard storage)

The LCD **and** the onboard SPI flash/NAND storage share one physical SPI bus.
Access from either core is serialized by a single mutex, `spi_mutex`, wrapped by
`spi_busy_wait()`. From [`src/pirate.c`](../../src/pirate.c):

```c
// gives protected access to spi (core safe)
void spi_busy_wait_internal(bool enable, const char *file, int line) {
    if (!enable) {
        BP_ASSERT(lock_get_caller_owner_id() == spi_mutex.owner);
        mutex_exit(&spi_mutex);
    } else {
        mutex_enter_blocking(&spi_mutex);
        BP_ASSERT(lock_get_caller_owner_id() == spi_mutex.owner);
    }
}
```

The macro is in [`src/pirate.h`](../../src/pirate.h):

```c
#define spi_busy_wait(ENABLE) spi_busy_wait_internal(ENABLE, __FILE__, __LINE__)
```

**Rules for any SPI transfer (LCD draw, storage read/write, scope, image):**

1. Call `spi_busy_wait(true)` **before** asserting CS / touching the bus.
2. Do the transfer.
3. Call `spi_busy_wait(false)` after de-asserting CS.
4. Always pair them — a missed `spi_busy_wait(false)` holds the mutex and
   deadlocks the other core's LCD/USB work.

Example pattern (LCD), from [`src/ui/ui_lcd.c`](../../src/ui/ui_lcd.c):

```c
static inline void lcd_write_start(void) {
    spi_busy_wait(true);
    gpio_put(DISPLAY_DP, 1);
    gpio_put(DISPLAY_CS, 0);
}
static inline void lcd_write_stop(void) {
    gpio_put(DISPLAY_CS, 1);
    spi_busy_wait(false);
}
```

The same `spi_busy_wait(true/false)` envelope wraps storage access in
`src/fatfs/tf_card.c`, `src/nand/spi_nand.c`, `src/pirate/shift.c`,
`src/display/scope.c`, and `src/commands/global/image.c`.

---

## Writing Onboard Flash / Storage While Core 1 Runs

Onboard config and captures live on an **SPI flash/NAND chip** accessed through
FatFS (`f_open`/`f_write`), **not** the RP2040 XIP program flash. So the safety
requirement is bus arbitration, not `multicore_lockout` / XIP interrupt
disabling. See `storage_save_mode()` and `storage_save_config()` in
[`src/pirate/storage.c`](../../src/pirate/storage.c).

**Procedure before writing storage from Core 0:**

1. Quiet the LCD so Core 1 stops hammering the shared SPI bus during your
   operation:
   ```c
   icm_core0_send_message_synchronous(BP_ICM_DISABLE_LCD_UPDATES);
   // ... f_open / f_write / f_close ...
   icm_core0_send_message_synchronous(BP_ICM_ENABLE_LCD_UPDATES);
   ```
   This is exactly what `ui_process.c` does around `syntax_run()` and what
   `cmd_selftest.c` / `logicanalyzer.c` do around their bus-heavy work.
2. The FatFS SPI driver already takes `spi_busy_wait()` internally, so you do not
   also wrap `f_write()` yourself — but you must not hold `spi_busy_wait(true)`
   across a blocking FatFS call (that would double-enter / deadlock).
3. Re-enable LCD updates when done.

> If you ever add true **XIP program-flash** writes (`flash_range_program`),
> that *does* require halting the other core (`multicore_lockout` or equivalent)
> and disabling interrupts — the current firmware does not do this anywhere, so
> treat it as a new, high-risk addition and review the Pico SDK rules first.

---

## Shared `system_config` State

`system_config` (see [`src/system_config.h`](../../src/system_config.h)) is a
global read by both cores. Core 0 writes most fields; Core 1 reads flags like
`terminal_usb_enable`, `lcd_screensaver_active`, `pin_changed`, and
`info_bar_changed` each loop.

- Flags that signal across cores are plain globals polled in the loop
  (`lcd_update_request`, `lcd_update_force` in `src/pirate.c`). Treat a cross-core
  flag as a one-way request, set by one core and cleared by the other — don't
  build read-modify-write sequences on them from both cores.
- PSU status is polled on Core 1 but can be disabled by Core 0. The code
  re-checks the enabled flag to dodge the race — from
  [`src/pirate/psu.c`](../../src/pirate/psu.c):
  ```c
  // Re-check enabled flag to avoid race condition with psu_disable() on other core
  if(error && psu_status.enabled) { ... }
  ```
  Follow this pattern: re-validate shared state after a slow check instead of
  trusting the first read.

---

## Do / Don't Checklist

**Do**

- Assume your command/mode code runs on **Core 0**; keep Core 1 code in `pirate.c`.
- Guard SPI (LCD + storage) with paired `spi_busy_wait(true/false)`.
- Disable LCD updates (`BP_ICM_DISABLE_LCD_UPDATES`) around long bus-heavy or
  storage operations, and re-enable after.
- Use `rx_fifo_try_get()` for terminal input inside a Core 0 busy loop.
- Use `BP_ASSERT_CORE0()` / `BP_ASSERT_CORE1()` to document and enforce intent.
- Re-check shared flags after slow operations (PSU-style) to avoid races.

**Don't**

- Don't call LCD/display, toolbar, or RGB render functions directly from Core 0,
  or command/protocol functions from Core 1 — send an ICM message instead.
- Don't add to `tx_fifo` / drain `rx_fifo` from the wrong core (deadlock).
- Don't call a queue's producer API from two cores (or consumer from two cores).
- Don't use a non-power-of-2 queue buffer size.
- Don't use `spsc_queue_add_blocking()` where the consumer core might be stalled.
- Don't hand-roll `multicore_fifo_push/pop`; use the `icm_*` helpers.
- Don't leave `spi_busy_wait(true)` unpaired, and don't nest it across a FatFS
  call that already takes the mutex.

---

## Real Pitfalls Documented in the Source

- **Raw FIFO desync** — `intercore_helpers.h` was added after a code review found
  sites that looped until Core 1 echoed "any" value, which could consume the
  wrong message. Now `bp_icm_raw_message_t` carries a `cnt` byte to catch
  desynchronization, and `icm_core0_send_message_synchronous()` is the sanctioned
  path.
- **Spinlock races replaced by SPSC** — `spsc_queue.h` notes it "replaces the
  spinlock-based queue which had disabled spinlocks causing potential race
  conditions."
- **Toolbar deadlock** — `src/toolbars/pin_watcher.c` explains Core1 toolbars set
  `.draw = NULL` and are rendered in a single `toolbar_update_blocking()` cycle
  *after* the Core0 draw loop, "to avoid the deadlock that would occur if
  `toolbar_update_blocking()` were called per-toolbar inside the pause envelope."
- **RP2350-E5 DMA erratum** — `src/binmode/logicanalyzer.c` clears `EN` on both
  DMA channels before `dma_channel_abort()` because aborting a chained channel
  can re-trigger it and hard-hang. Not cross-core, but a reminder that silicon
  errata interact badly with the LA capture path that also toggles LCD/RGB IRQs.

---

## Related Documentation

- [dual_core.md](../references/dual_core.md) — architecture, queue internals, memory barriers, data flow
- [bio_pin_guide.md](bio_pin_guide.md) — pin ownership (Core 0 claims pins)
- [new_command_guide.md](new_command_guide.md) — command handlers (run on Core 0)
- Source: [`src/pirate.c`](../../src/pirate.c), [`src/spsc_queue.h`](../../src/spsc_queue.h), [`src/pirate/intercore_helpers.h`](../../src/pirate/intercore_helpers.h), [`src/usb_rx.c`](../../src/usb_rx.c), [`src/usb_tx.c`](../../src/usb_tx.c), [`src/pirate/storage.c`](../../src/pirate/storage.c), [`src/debug_rtt.h`](../../src/debug_rtt.h)
