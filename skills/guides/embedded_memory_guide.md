# Embedded Variable Scope and RAM Usage

<!-- Copyright (c) 2026 Bus Pirate (http://buspirate.com) -->

> Rules for choosing variable scope, lifetime, and storage representation in firmware for the RP2040/RP2350.

> **PR policy:** Avoidable global/static variables and multiple related persistent booleans that should be flag bits are rejectable defects. Reviewers must request revision, not accept them as harmless style differences.

---

## Overview

Bus Pirate firmware targets an RP2040/RP2350 with limited SRAM, no MMU, no process teardown, and a dual-core execution model. Do not write firmware as if it were a desktop program with effectively unlimited RAM or automatic cleanup when a process exits.

Every global, file-scope `static`, and function-scope `static` has storage for the lifetime of the firmware. It consumes memory continuously, whether or not the feature is active.

Choose storage in this order:

1. Keep a value in a register or pass it directly when the compiler and API permit.
2. Use a function-local automatic variable for short-lived state.
3. Pass a caller-owned buffer or state object by pointer.
4. Use persistent subsystem state only when the value must survive between calls.
5. Pack related persistent booleans into a flag word when it is clear and safe.

Minimizing lifetime is usually more important than minimizing the source declaration's apparent size.

## Related Guides

- [dual_core_safety_guide.md](dual_core_safety_guide.md) — lifetime and synchronization across cores
- [fullscreen_ui_guide.md](fullscreen_ui_guide.md) — stack versus shared-buffer arena choices
- [storage_guide.md](storage_guide.md) — persistent configuration versus runtime state

## Prefer the Narrowest Scope

Do not create global or `static` storage merely because it is convenient for several lines of code. Put a value in the function that owns its lifetime.

Avoid:

```c
uint32_t value = 0;

void process_many(void) {
    while (keep_running) {
        value = process_one(value);
    }
}
```

Prefer:

```c
void process_many(void) {
    uint32_t value = 0;

    while (keep_running) {
        value = process_one(value);
    }
}
```

The local value exists only while `process_many()` is active. `process_many()` still owns the state, but the firmware no longer reserves persistent RAM for it.

If the loop never returns during normal operation, account for the fact that its local variables can remain on the stack for the entire running session. Persistent stack use is still stack use and may be worse than one small persistent object.

### File-scope `static`

`static` at file scope limits visibility, but it does not make storage temporary. Use it only when the value must:

- Persist across calls.
- Belong to the subsystem represented by that file.
- Not be exposed to other translation units.
- Be independently initialized before the owning API runs.

Do not use file-scope `static` as a replacement for function parameters or a caller-owned context object.

### Function-scope `static`

A function-local `static` also has persistent lifetime. It is appropriate for true one-time initialization or state inseparable from that function. It is not a shortcut for putting large or frequently changed data in hidden global storage.

## Preserve Required Lifetime

Automatic variables are lost when their function returns. A local variable is wrong if the state must:

- Be observed by a later call.
- Be changed by an interrupt callback.
- Cross Core 0/Core 1 ownership boundaries.
- Remain valid after an asynchronous operation or timeout.
- Be addressed by a pointer retained beyond the call.

In these cases, place state in an explicit persistent owner such as a subsystem state structure, mode state, command state, or the existing `system_config` structure when it represents actual system configuration.

Returning or retaining a pointer to a function-local object is always a bug:

```c
uint8_t* allocate_bad(void) {
    uint8_t bytes[32];
    return bytes; // invalid after return
}
```

## Stack Use

Automatic local variables use the current execution stack. They consume no global SRAM directly, but they consume stack capacity while their function is active.

Keep stack usage modest, especially in:

- Long call chains.
- Interrupt or timer callback paths.
- Nested parsing and formatting functions.
- Mode/command code running from the prompt loop.
- Functions on Core 1 where USB, display, and callback depth must be considered.

### Treat 512 bytes as a warning threshold

An individual local object larger than roughly 512 bytes deserves review. This is a practical guardrail, not a guaranteed stack size or a hard language limit. Total stack use is the important value:

- Local objects in the current function.
- Locals in every caller still on the stack.
- Interrupt/callback overhead.
- Alignment, spills, and compiler-generated temporaries.

Do not declare large buffers in `main()` to avoid an array on the global map. `main()` and top-level loops normally do not return, so their local objects remain resident for the lifetime of the core and can hide the same memory cost on the stack.

If a 64-byte or 100-byte context is easier to reason about on the stack, use it on the stack. Do not create persistent state merely to save a few well-bounded stack bytes.

## Pass Large Data by Reference

Passing a large structure by value can copy it for the callee. Pass a pointer to the caller-owned object:

```c
struct packet {
    uint8_t header[32];
    uint8_t payload[256];
};

void packet_parse(const struct packet* packet);

void command_handler(void) {
    struct packet packet;
    load_packet(&packet);
    packet_parse(&packet);
}
```

Use `const` on pointer parameters when the callee does not modify the data. A pointer passes the address, but does not change the lifetime of the local object: the callee must finish using it before the caller returns.

For large buffers, choose an explicit owner:

- Existing static hardware/IO buffer when the subsystem already requires persistent storage.
- Caller-local buffer for one bounded operation.
- Named state-structure member for data that must survive an operation.
- Streaming/chunked processing when the full object does not need to exist at once.

Avoid dynamic allocation for a buffer merely because it is large. There is no process exit that reliably cleans up firmware allocations.

## Pack Persistent Boolean State

Persistent booleans are sometimes required. When several independent booleans describe one subsystem, prefer named bits in a flag word over unrelated persistent booleans.

### Avoid

```c
static bool rx_loaded = false;
static bool tx_loaded = false;
static bool rx_frame_buf_restart = false;
static bool rx_frame_printf_restart = false;
static bool mod_freq_waiting = false;
```

### Prefer

The canonical repository example is [`src/pirate/irio_pio.c`](../../src/pirate/irio_pio.c):

```c
enum irio_pio_flag {
    IRIO_PIO_RX_LOADED = (1u << 0),
    IRIO_PIO_TX_LOADED = (1u << 1),
    IRIO_PIO_RX_FRAME_BUF_RESTART = (1u << 2),
    IRIO_PIO_RX_FRAME_PRINTF_RESTART = (1u << 3),
    IRIO_PIO_MOD_FREQ_WAITING = (1u << 4),
};

#define IRIO_PIO_FLAG_IS_SET(flag) ((irio_pio_flags & (uint32_t)(flag)) != 0u)
#define IRIO_PIO_FLAG_SET(flag) (irio_pio_flags |= (uint32_t)(flag))
#define IRIO_PIO_FLAG_CLEAR(flag) (irio_pio_flags &= ~(uint32_t)(flag))

static uint32_t irio_pio_flags;
```

This stores all five states in one 32-bit persistent word and leaves 27 bits available for future flags.

Do not hard-code an exact memory saving without checking the target ABI and linker map. `_Bool`/`bool` is typically one byte with this ARM GCC configuration, not four bytes. Alignment, nearby variables, access code, and optimization affect the final result. The flag word is still the preferred representation for several related persistent booleans because it makes the state set explicit and avoids one persistent object per state.

### Flag rules

- Define one-bit values with `1u << n`.
- Give every bit a descriptive subsystem-prefixed name.
- Use `uint32_t` for the storage unless a smaller verified type is appropriate.
- Initialize by assignment to zero, and clear known bits during subsystem reset.
- Prefer central helper macros or inline functions for test/set/clear.
- Do not reuse a bit after it has been published to another module.
- Update both the declaration and any reset/diagnostic code when adding a flag.

Bitmasks can be combined for setting:

```c
IRIO_PIO_FLAG_SET(IRIO_PIO_RX_LOADED |
                  IRIO_PIO_RX_FRAME_BUF_RESTART |
                  IRIO_PIO_RX_FRAME_PRINTF_RESTART);
```

Do not use a packed flag word when the values are not booleans, when bit operations would obscure critical state transitions, or when each state requires independent atomic or externally visible semantics.

### Concurrency warning

Set/clear operations are read-modify-write operations. If the same flag word can be changed from multiple execution contexts, the last writer can erase another writer's bit update.

For ISR, timer, Core 0/Core 1, or mixed ownership:

1. Establish a single writer whenever possible.
2. Use the repository's inter-core synchronization patterns if ownership is shared.
3. Protect concurrent updates with the appropriate critical section or atomic primitive.
4. Mark volatile only when volatile object access is actually required; it is not a synchronization mechanism.

Read [dual_core_safety_guide.md](dual_core_safety_guide.md) before packing state shared across cores.

## `const` Data and Lookup Tables

Do not confuse scope with initialized-data placement. A large table must not be made `static` merely to claim that it is "persistent."

- Prefer `static const` for private immutable tables instead of writable static storage.
- Confirm that large lookup tables remain in flash in the generated linker map/section listing.
- Avoid accidentally copying a `const` table to the stack or loading it into a structure at runtime.
- Do not cast away `const` to modify lookup data.

With the firmware's RP2040/RP2350 flash/XIP configuration, immutable `static const` data should normally remain read-only in flash. Verify unusual alignment, attributes, or generated code rather than assuming.

## Global Data Checklist

Before adding any global or `static` variable, answer:

1. Must this value survive return from the current function?
2. Which one function or subsystem owns it?
3. Can it be an automatic local, parameter, or context member instead?
4. If several values share a lifetime, should they be one state structure?
5. Could persistent booleans be represented as named bits?
6. Is the value ever accessed from an ISR, timer, or another core?
7. What initialization and reset path returns it to a known state?
8. Is a buffer large enough to warrant streaming or caller-owned storage?
9. Can `const` keep immutable data in flash?
10. Did the map file or size report show an unacceptable SRAM increase?

Do not make unrelated data global only so multiple functions can avoid an extra pointer parameter. Pass the state pointer explicitly unless the state truly represents process-wide system state.

## Pull Request Review Checklist

For every new global, `static`, or persistent-looking declaration:

- [ ] The guide's storage-order decision was applied.
- [ ] The value cannot be caller-local, a parameter, or part of an existing caller-owned context.
- [ ] A function-scope `static` is not being used to hide persistent state.
- [ ] A large local is not being placed in a non-returning `main()`/loop to conceal its lifetime.
- [ ] The owning subsystem, reset path, and cross-core/ISR access are explicit.
- [ ] Multiple persistent booleans were evaluated for a packed flag word.
- [ ] Large structures are passed by pointer, with `const` when read-only.
- [ ] The change was reviewed against `.bss`, `.data`, and peak stack use.

Reviewers should leave a blocking comment whenever this checklist exposes avoidable persistent state. "It works" and "the compiler may optimize it" are not sufficient justifications.

## Validation

Use the existing build and linker output to check the impact:

- Prefer a local variable or explicit state object when lifetime permits.
- Inspect `.bss`, `.data`, and stack-related warnings in the linker output.
- Build for the affected RP2040 and/or RP2350 target.
- Exercise the deepest call path and maximum input sizes.
- Check cross-core and ISR access against the synchronization rules.

A code-size reduction is not automatically an SRAM reduction, and a lower `.bss` size can be offset by a larger stack requirement. Review both persistent storage and peak call depth.

## Related Documentation

- [dual_core_safety_guide.md](dual_core_safety_guide.md) — Core ownership, queues, and shared-state synchronization
- [build_system_guide.md](build_system_guide.md) — Building and inspecting firmware targets
- [debugging_guide.md](debugging_guide.md) — Runtime debugging and hard-fault investigation
- [`src/pirate/irio_pio.c`](../../src/pirate/irio_pio.c) — Repository example of persistent boolean state packed into a flag word
