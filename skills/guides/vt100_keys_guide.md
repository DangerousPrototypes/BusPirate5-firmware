# Using the Shared VT100 Key Decoder

<!-- Copyright (c) 2026 Bus Pirate (http://buspirate.com) -->

> How to decode terminal keys consistently in Bus Pirate fullscreen apps, editors, menus, and toolbar focus handlers.

---

## Use the Shared Decoder

Do not add a new private parser for arrows, Home/End, Page Up/Down, Delete, Insert, or F-keys.

Use [`src/lib/vt100_keys/vt100_keys.h`](../../src/lib/vt100_keys/vt100_keys.h), which provides:

- One virtual key-code enum.
- A blocking decoder with one optional non-blocking reader.
- One-key pushback.
- A pure CSI/SS3 decoder for components that already own their byte reads.
- A non-blocking RX FIFO helper for toolbar focus handling.

## Key Codes

Printable ASCII and control characters are returned as their original 0x00-0x7F values. Special terminal keys use values beginning at `0x100`.

Examples:

```c
VT100_KEY_CTRL_Q
VT100_KEY_TAB
VT100_KEY_ENTER
VT100_KEY_ESC
VT100_KEY_BACKSPACE
VT100_KEY_UP
VT100_KEY_DOWN
VT100_KEY_LEFT
VT100_KEY_RIGHT
VT100_KEY_HOME
VT100_KEY_END
VT100_KEY_DELETE
VT100_KEY_PAGEUP
VT100_KEY_PAGEDOWN
VT100_KEY_F1
VT100_KEY_F10
VT100_KEY_F12
```

Compare decoded keys directly against these constants. Do not create a second enum for the same values.

## I/O Callback Contract

The decoder needs one required blocking read:

```c
int my_read_blocking(char *c);
```

It must read exactly one byte and return `1` on success or `-1` on error.

Optionally provide a non-blocking read:

```c
int my_read_try(char *c);
```

Return:

- `1` if a byte was read.
- `0` if no byte is available.

Supplying the non-blocking reader lets the decoder distinguish a bare Escape key from the start of an escape sequence without indefinitely blocking.

## Full Decoder Lifecycle

For a component that owns its input loop:

```c
vt100_key_state_t keys;
vt100_key_init(&keys, my_read_blocking, my_read_try);

for (;;) {
    int key = vt100_key_read(&keys);
    if (key < 0) break;

    switch (key) {
        case VT100_KEY_LEFT:
            break;
        case VT100_KEY_F10:
            break;
        case VT100_KEY_CTRL_Q:
            return;
    }
}
```

Initialize once per app/state object. Do not reinitialize while buffered bytes or pushback state still need to be preserved.

### Bare Escape behavior

With `read_try`:

- A complete escape sequence is decoded.
- ESC followed by no available byte returns `VT100_KEY_ESC`.

Without `read_try`, the decoder falls back to blocking reads. That model is appropriate only when the caller intentionally wants to wait for the next sequence byte.

## Pushback

The decoder has one pushed-back key slot:

```c
vt100_key_unget(&keys, key);
```

The next `vt100_key_read()` returns that key immediately and clears the slot.

Use pushback when a higher-level component consumes a key but decides the application should process it:

```c
if (action == MENU_RESULT_PASSTHROUGH && menu_state.unhandled_key) {
    ui_app_unget_key(&app, menu_state.unhandled_key);
}
```

Do not use a second app-level `read_key_pushback` variable around `ui_app` or another state that already uses `vt100_key_unget()`.

## `ui_app` Integration

Most fullscreen apps should use `ui_app`, which initializes `vt100_keys` automatically:

```c
ui_app_t app;
ui_app_open(&app);

int key = ui_app_read_key(&app);
ui_app_unget_key(&app, key);

ui_app_close(&app);
```

This is the preferred path for new Core 0 UI code. Do not recreate the RX FIFO callback wrappers from `ui_app.c`.

See [fullscreen_ui_guide.md](fullscreen_ui_guide.md).

## Menu Integration

`vt100_menu` defaults to the shared `VT100_KEY_*` values. New callers should not override the menu `key_*` fields unless they are integrating a legacy editor whose input enum cannot be changed.

```c
vt100_menu_state_t menu;
vt100_menu_init(&menu, defs, count, 1, cols, rows,
                read_key_without_args, ui_app_write_out_cb);
```

Handle F-keys through the shared decoder:

```c
if (vt100_menu_check_trigger(&menu, key)) {
    int action = vt100_menu_run(&menu);
    if (action == MENU_RESULT_PASSTHROUGH && menu.unhandled_key) {
        ui_app_unget_key(&app, menu.unhandled_key);
    }
}
```

See [vt100_menu_guide.md](vt100_menu_guide.md).

## Pure CSI Decoding

If a component must retain its existing buffering or event loop, decode already-read bytes with:

```c
int key = vt100_key_decode_csi(seq, len);
```

`seq` starts after ESC:

```c
const char seq[] = { '[', '2', '1', '~' };
int key = vt100_key_decode_csi(seq, 4); /* VT100_KEY_F10 */
```

This is a pure lookup with no I/O and no state. It is the preferred integration point for linenoise-style readers that cannot adopt `vt100_key_read()`.

Supported forms include:

- CSI cursor keys: `ESC [ A/B/C/D`
- Home/End: CSI `H/F` and SS3 `H/F`
- Numeric CSI: `ESC [ 1~`, `2~`, `3~`, `4~`, `5~`, `6~`, `7~`, `8~`
- Function keys: CSI `11~` through `24~` with the terminal gaps handled by the implementation
- SS3 F1-F4: `ESC O P/Q/R/S`

If a new terminal sequence is required, extend the shared decoder and add a host test. Do not special-case it in one consumer.

## RX FIFO Toolbar Path

Some Core 0 focus routing reads the first byte non-blockingly before it knows whether the key is an escape sequence. Use:

```c
char first;
if (rx_fifo_try_get(&first)) {
    int key = vt100_key_read_rx_fifo(first);
}
```

`vt100_key_read_rx_fifo()`:

- Is embedded-only (`BP_EMBEDDED`).
- Reads remaining bytes non-blockingly.
- Never blocks the Core 0 command loop.
- Returns the raw byte when the first byte is not ESC.

Do not call it from Core 1. Keep RX FIFO consumption on Core 0.

## Editors and Existing Wrappers

The `hx` and `kilo` integrations intentionally retain their editor-facing wrapper functions, but the wrappers call the shared decoder. When touching those integrations:

- Keep editor-specific key enums compatible with `VT100_KEY_*`.
- Keep wrapper I/O callbacks in the editor compatibility layer.
- Replace parser logic with `vt100_key_read()` or `vt100_key_decode_csi()`, not another copy.
- Preserve host/desktop build paths behind the repository's existing conditional compilation.

## Testing

Run the shared host test whenever changing key mappings:

```bash
gcc -I src -o tests/test_vt100_keys \
    tests/test_vt100_keys.c src/lib/vt100_keys/vt100_keys.c
tests/test_vt100_keys
```

Add coverage for:

- Every new key sequence.
- Bare ESC.
- Incomplete sequence behavior.
- Pushback.
- SS3 and CSI variants.
- The non-blocking RX FIFO helper when applicable.

## Common Mistakes

- Creating a per-app key enum that duplicates `VT100_KEY_*`.
- Adding a second one-key pushback buffer around `ui_app`.
- Treating `VT100_KEY_ENTER` as `'\n'`; terminal input commonly returns CR (`0x0d`).
- Blocking Core 0 while waiting for an escape sequence in toolbar focus mode.
- Parsing escape bytes in menu code instead of using the supplied decoded key callback.
- Handling `VT100_KEY_F10` inside a private parser instead of extending `vt100_keys`.

## Related Documentation

- [fullscreen_ui_guide.md](fullscreen_ui_guide.md) — Fullscreen lifecycle, menus, widgets, and `ui_app`
- [vt100_menu_guide.md](vt100_menu_guide.md) — Menu integration and passthrough
- [new_toolbar_guide.md](new_toolbar_guide.md) — Focusable toolbar key contract
- [dual_core_safety_guide.md](dual_core_safety_guide.md) — Core ownership and RX FIFO rules
- [`src/lib/vt100_keys/vt100_keys.h`](../../src/lib/vt100_keys/vt100_keys.h)
- [`tests/test_vt100_keys.c`](../../tests/test_vt100_keys.c)
