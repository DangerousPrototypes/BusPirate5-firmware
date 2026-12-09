# Building a Fullscreen VT100 UI

<!-- Copyright (c) 2026 Bus Pirate (http://buspirate.com) -->

> A guide to composing fullscreen Bus Pirate applications from the current shared UI modules.

---

## Choose the Highest-Level API

Do not hand-build fullscreen UI infrastructure when an existing component already owns it.

| Need | Use |
|------|-----|
| Plain fullscreen app with custom drawing | `ui_app` |
| Memory workflow with action/device/file configuration and optional hex editor | `ui_mem_gui` |
| Data-driven row of spinners, checkboxes, numbers, files, and buttons | `ui_config_bar` |
| Confirmation, text/number entry, or operation progress overlay | `ui_popup` |
| Select or enter a file on storage | `ui_file_pick` |
| Menu bar and popup menu | `vt100_menu` |
| Decode terminal arrows, function keys, controls, and pushback | `vt100_keys` |

Read the component header before writing code. Reference implementation: [`src/commands/eeprom/eeprom_i2c_gui.c`](../../src/commands/eeprom/eeprom_i2c_gui.c).

## Read First

- [vt100_menu_guide.md](vt100_menu_guide.md) — menu definitions and lifecycle
- [vt100_keys_guide.md](vt100_keys_guide.md) — shared terminal key decoder
- [dual_core_safety_guide.md](dual_core_safety_guide.md) — fullscreen output and core restrictions
- [embedded_memory_guide.md](embedded_memory_guide.md) — stack, static state, and arena planning

## Runtime and Safety Model

Fullscreen UI code is command/UI code and runs on Core 0.

- Use the normal Core 0 RX FIFO and TX FIFO helpers supplied by `ui_app`.
- Do not draw by calling toolbar, LCD, RGB, or Core 1 services directly.
- `ui_app_open()` pauses Core 1 toolbar updates. Always close the app on every normal exit path.
- `ui_app_close()` restores the original screen, scroll region, cursor position, and toolbar updates.
- Do not keep long-lived UI state in globals when caller-owned context or the shared big-buffer arena will suffice.
- Keep terminal buffers and application context small; the Core 0 stack is 4 KB. Allocate large scratch/editor arenas through `mem_alloc()` or a caller-owned buffer.

Read [dual_core_safety_guide.md](dual_core_safety_guide.md) and [embedded_memory_guide.md](embedded_memory_guide.md) before adding terminal output, queues, static state, or large buffers.

## Plain Fullscreen App: `ui_app`

`ui_app_t` is the small common scaffold. Stack-allocate one per app:

```c
ui_app_t app;
ui_app_open(&app);

while (running) {
    int key = ui_app_read_key(&app);
    ui_app_write_str("...");
    /* draw and process key */
}

ui_app_close(&app);
```

`ui_app_open()`:

1. Snapshots terminal rows and columns.
2. Pauses toolbar drawing.
3. Enters the VT100 alternate screen.
4. Resets the scroll region and clears the screen.
5. Drains stale input.
6. Initializes `vt100_keys`.

`ui_app_close()` reverses the terminal state and resumes toolbar updates.

Use:

- `ui_app_read_key(&app)` for decoded ASCII or `VT100_KEY_*` values.
- `ui_app_unget_key()` when a menu passes an unhandled key back to the app.
- `ui_app_write_str()` for C strings.
- `ui_app_write_buf()` for known-length buffers.
- `ui_app_write_out_cb()` as the `int (*)(int, const void*, int)` callback expected by menus and widgets.
- `ui_app_drain_rx()` only at an explicit lifecycle boundary.

Do not replace this lifecycle with raw `\x1b[?1049h` sequences in new applications.

## VT100 Input

Use the shared `vt100_keys` implementation documented in [vt100_keys_guide.md](vt100_keys_guide.md). A new fullscreen app must not grow another private escape-sequence parser.

Typical patterns:

```c
int key = ui_app_read_key(&app);

switch (key) {
    case VT100_KEY_LEFT:
    case VT100_KEY_RIGHT:
    case VT100_KEY_F10:
    case VT100_KEY_CTRL_Q:
        break;
}
```

If `vt100_menu_check_trigger()` consumes a menu-triggering key but returns a passthrough key in `menu_state.unhandled_key`, push it back before the next normal app read.

## Menus

Read [vt100_menu_guide.md](vt100_menu_guide.md) for the menu definition and callback details.

For a plain fullscreen app:

1. Define menu items as `vt100_menu_item_t`.
2. Define top-level menus as `vt100_menu_def_t`.
3. Initialize a stack-local `vt100_menu_state_t` after opening `ui_app`.
4. Provide a no-argument read-key wrapper if the component needs `int (*)(void)`.
5. Pass `ui_app_write_out_cb` and a repaint callback.
6. Feed keys to `vt100_menu_check_trigger()` before normal application handling.
7. Dispatch action IDs returned by `vt100_menu_run()`.

`ui_mem_gui` already owns the menu loop. When using it, only provide `extra_menus`, `option_items`, and `menu_dispatch`.

## Config Bars

Use `ui_config_bar` when the application has a row of fields that should share:

- Tab/Left/Right focus navigation.
- Up/Down value changes.
- Enter activation.
- Space toggling for checkboxes.
- Visibility and ready-state handling.

Define fields as a `const ui_field_def_t[]` unless a value-dependent list must be patched at runtime.

```c
static const ui_field_def_t fields[] = {
    [0] = {
        .type = UI_FIELD_SPINNER,
        .width = 9,
        .label = "Action",
        .spinner = {
            .options = action_names,
            .count = ACTION_COUNT,
            .wrap = true,
        },
        .get_int = get_action,
        .set_int = set_action,
    },
};
```

Supported field types:

| Type | Input behavior |
|------|----------------|
| `UI_FIELD_SPINNER` | Up/Down cycles options; Enter advances focus |
| `UI_FIELD_CHECKBOX` | Space/Enter/Up/Down toggles |
| `UI_FIELD_NUMBER` | Up/Down adjusts; Enter opens a number popup |
| `UI_FIELD_FILE` | Enter opens `ui_file_pick` |
| `UI_FIELD_BUTTON` | Enter calls `on_activate`; `ready` can disable it |

Initialize a stack-local bar state:

```c
ui_config_bar_t bar;
ui_config_bar_init(&bar, fields, count_of(fields), &ctx, 2,
                   app.cols, app.rows);
bar.write_out = ui_app_write_out_cb;
bar.read_key = app_read_key_without_args;
bar.repaint = repaint_screen;
```

Process each decoded key:

```c
if (ui_config_bar_handle_key(&bar, key)) {
    repaint_screen();
} else {
    /* application-specific key handling */
}
```

After a popup or file picker closes, repaint the parent screen. The widgets draw overlays; they do not preserve or recreate all pixels behind themselves.

## Popups

Create an I/O description using the parent app's dimensions and output callback:

```c
ui_popup_io_t io = {
    .write_out = ui_app_write_out_cb,
    .cols = app.cols,
    .rows = app.rows,
};
```

Available popup operations:

- `ui_popup_confirm()` for yes/no confirmation. Use `UI_POPUP_DANGER` for destructive work.
- `ui_popup_text_input()` for caller-owned strings.
- `ui_popup_number()` for validated decimal/hex numbers.
- `ui_popup_progress_open()` plus progress/message/warning/error updates for a running operation.

Progress popup state is caller-owned and can live on the stack. Always finish with `ui_popup_progress_finish()`, then call `ui_popup_progress_wait()` if the result must be acknowledged.

Do not run popup terminal I/O from Core 1 or an interrupt callback.

## File Picker

Standalone:

```c
char file[64];
bool selected = ui_file_pick("bin", file, sizeof(file), NULL);
```

With `io == NULL`, the picker owns a fullscreen `ui_app` lifecycle.

Embedded in a parent UI:

```c
ui_file_picker_io_t io = {
    .read_key = app_read_key_without_args,
    .write_out = ui_app_write_out_cb,
    .repaint = repaint_screen,
    .cols = app.cols,
    .rows = app.rows,
};
bool selected = ui_file_pick(NULL, file, sizeof(file), &io);
```

In an embedded picker, the parent remains responsible for lifecycle and repaint. Use 13 bytes for a traditional 8.3 filename, or a larger caller buffer when the surrounding API permits it.

## Memory-Operation Apps: `ui_mem_gui`

Use `ui_mem_gui` for workflows shaped like:

1. Choose action, device, file, and options.
2. Validate the configuration.
3. Optionally confirm destructive work.
4. Execute read/write/erase/verify/test.
5. Report progress and errors.
6. Optionally display the result in the embedded hex editor.

The application owns a context object:

```c
typedef struct {
    int action;
    int device_idx;
    char file_name[64];
    bool verify;
} my_ctx_t;
```

It then supplies:

- `fields` and `field_count`.
- `execute` callback.
- Optional `pre_check`, `needs_confirm`, and `config_ready`.
- Optional `post_execute_load`.
- Optional extra menus and `menu_dispatch`.
- Optional hex-editor enablement.
- Caller-owned or framework-owned arena storage.

The execute callback receives `ui_mem_gui_ops_t`; use its `message`, `progress`, `error`, `warning`, and `clear` callbacks rather than drawing directly into popup coordinates.

To launch execution from a button:

```c
static void on_execute(void *ctx) {
    (void)ctx;
    ui_mem_gui_request_execute();
}
```

The next template-loop iteration performs `pre_check`, optional confirmation, and then `execute`.

### Memory ownership

If `arena_buf` is `NULL`, `ui_mem_gui_run()` allocates the shared editor buffer itself.

If the app needs state plus editor storage from one allocation, reserve the app structures from the start of the big buffer and pass the remainder:

```c
uint8_t *buf = mem_alloc(BIG_BUFFER_SIZE, BP_BIG_BUFFER_EDITOR);
if (!buf) return false;

my_ctx_t *ctx = (my_ctx_t *)buf;
size_t offset = (sizeof(*ctx) + 3u) & ~3u;

ui_mem_gui_config_t config = {
    .ctx = ctx,
    .arena_buf = buf + offset,
    .arena_size = BIG_BUFFER_SIZE - offset,
    /* ... */
};

bool result = ui_mem_gui_run(&config);
mem_free(buf);
return result;
```

The allocated object must remain aligned. The application owns `buf` until `ui_mem_gui_run()` returns.

## Hex Editor Integration

When `enable_hex_editor` is true, `ui_mem_gui` owns `hx_embed_init()`, cleanup, editor/menu construction, and focus switching.

Application code should:

- Load files with `hx_embed_load()`.
- Load in-memory data with `hx_embed_load_buffer()`.
- Query `hx_embed_editor()` only when needed by the operation.
- Never create a competing alt-screen around an embedded hex editor.
- Do not free an editor arena until `ui_mem_gui_run()` returns.

## Rendering and Key Rules

- Build menus and field definitions before entering the main loop, unless values intentionally change.
- Repaint the full parent screen after an overlay closes.
- Route terminal output through `ui_app_write_str`, `ui_app_write_buf`, or callbacks supplied by the framework.
- Test that every error and cancellation path reaches `ui_app_close()` or returns from `ui_mem_gui_run()`.
- A widget that consumes a key returns `true`; otherwise pass the key to the next layer.
- Process menu triggers before normal app keys, and support menu passthrough.
- Hide the cursor only when the active renderer expects it hidden.

## Testing and Validation

For a new fullscreen UI:

- [ ] Build the affected firmware targets.
- [ ] Test an 80×24 terminal and the project's configured minimum dimensions.
- [ ] Exercise every field type used.
- [ ] Open and cancel popups, number inputs, and file picker.
- [ ] Verify menu passthrough and F10/Ctrl-Q/Escape behavior.
- [ ] Test confirmation, pre-check failure, execute success, and execute failure.
- [ ] Exit from every path and verify toolbar rendering and prompt position recover.
- [ ] Run heavy terminal output and verify no VT100 interleaving.
- [ ] Confirm peak stack use remains bounded and large buffers come from caller/arena storage.

## Related Documentation

- [vt100_keys_guide.md](vt100_keys_guide.md) — Shared key decoder API
- [vt100_menu_guide.md](vt100_menu_guide.md) — Menu bars and popup menus
- [new_toolbar_guide.md](new_toolbar_guide.md) — Core 1 toolbar rendering
- [dual_core_safety_guide.md](dual_core_safety_guide.md) — Core 0/Core 1 terminal restrictions
- [embedded_memory_guide.md](embedded_memory_guide.md) — Stack, RAM, and arena decisions
- [`src/ui/ui_app.h`](../../src/ui/ui_app.h)
- [`src/ui/ui_popup.h`](../../src/ui/ui_popup.h)
- [`src/ui/ui_config_bar.h`](../../src/ui/ui_config_bar.h)
- [`src/ui/ui_mem_gui.h`](../../src/ui/ui_mem_gui.h)
- [`src/ui/ui_file_picker.h`](../../src/ui/ui_file_picker.h)
