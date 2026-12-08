# Generating Terminal Snippets and Screencasts

<!-- Copyright (c) 2026 Bus Pirate (http://buspirate.com) -->

> A guide to creating `autosnip` and `autocast` scripts for documentation of new or changed Bus Pirate commands and modes.

---

## Overview

The documentation repository uses two Python tools in `docs-hugo/tools/`:

| Tool | Purpose | Generated files | Default output |
|------|---------|-----------------|----------------|
| `autosnip.py` | Static HTML rendering of a VT100 terminal session | `<capture-id>.vt1`, `<capture-id>.html` | `docs-hugo/static/snippets/` |
| `autocast.py` | asciinema-compatible recording with chapter markers | `<capture-id>.json` | `docs-hugo/static/screencast/` |

Both tools read a plain-text command file from `docs-hugo/tools/`. One text line is one terminal entry or one capture control action.

The human-readable embedding instructions are in:

- `docs-hugo/content/docs/development/documentation.md`
- [documentation.md](../../docs-hugo/content/docs/development/documentation.md) in the checkout

Activate the documentation submodule before attempting to edit or capture:

```bash
git submodule update --init --recursive docs-hugo
```

## When to Capture

Create or update captures when user-visible terminal behavior changes, including:

- A new command, command action, or command flag.
- A changed mode setup flow, prompt, status line, or bus output.
- A changed help listing, warning, error, range, or default.
- A new command sequence that should be shown in the public command or protocol reference.
- A tutorial where terminal interaction is important enough for an asciinema recording.

Use a static `autosnip` for one concept or one short result. Use `autocast` for a longer end-to-end interaction, setup flow, or demonstration where chapter navigation is useful.

Do not generate a capture for every possible help line or option. Capture the minimum set needed to explain the feature accurately.

## Script Language

The language is line-oriented and intentionally simple.

### Command line

A non-empty line sends that text to the Bus Pirate followed by Enter:

```text
m i2c
400
1
```

The tools wait for the Bus Pirate prompt after each line. A command may contain spaces and Bus Pirate syntax exactly as typed by a user:

```text
W 3.3 100
scan
[0xa0 0x00 0x12]
```

Do not add shell quoting, arrows, prompts, or line continuations. Each line is sent literally before the first `#`.

### Capture start

A line whose first non-whitespace character is `#` and whose text is not `stop` opens a capture:

```text
# cmdref-newcmd-help
```

The rest of the line is the capture ID, with no file extension. The tools append their generated extension automatically.

Keep capture IDs unique and lowercase. Never put slashes or spaces in an ID.

### Capture end

Use this exact control line:

```text
# stop
```

Use `# stop` consistently. The parsers trim whitespace and would also accept `#stop`, but the spaced form is the repository convention.

Only output between the start line and `# stop` is included. Setup before the start and cleanup after `# stop` are intentionally excluded.

### Inline comments

The two tools interpret comments differently.

For `autosnip.py`, text after the first `#` is discarded:

```text
m i2c # Enter I2C mode
```

Only `m i2c` is sent.

For `autocast.py`, text after the first `#` becomes an asciinema chapter marker:

```text
m i2c # Enter I2C mode
```

The command `m i2c` is sent, and `Enter I2C mode` is recorded as a marker.

Use inline marker comments only after the cast capture has been opened. Commands used for hidden setup before the opening `# <capture-id>` line must not contain `#` comments, because there is not yet an asciinema file to receive the marker.

Use short, user-readable marker text in cast scripts. Add markers at setup changes, major actions, errors, and result transitions so the cast is navigable.

Do not use `#` inside a Bus Pirate command. The tools do not support literal hash characters in command text, and only the text after the first `#` is treated as the comment.

### Multiple captures

One snip input file may generate many separate captures:

```text
# cmdref-newcmd-help
newcmd -h
# cmdref-newcmd-run
newcmd run
# stop
```

When the next start marker appears while a capture is open, `autosnip.py` closes the first capture before opening the next. Using `# stop` before a later setup sequence is clearer and avoids accidental capture boundaries.

For casts, normally use one continuous capture per script. Multiple cast files are supported by the parser, but cleanly starting and ending one cast makes the script easier to repeat.

### Blank lines

Avoid blank lines. Blank lines are processed as empty commands and can cause an unnecessary Enter or wait. Use setup outside capture markers instead of blank separators.

## Raw Keys and Fullscreen Commands

Send terminal keys atomically without appending Enter:

```text
<ctrl-q wait=prompt>
<ctrl-s wait=0.5>
<tab>
<esc>
<f10>
<left wait=0.5>
```

Supported names include `ctrl-a` through `ctrl-z`, `tab`, `esc`, `enter`, arrows, Home/End, Page Up/Down, Insert/Delete, Backspace, and F1-F12. Combine keys with `<keys ctrl-s,enter wait=0.5>`.

Use `wait=prompt` when the key exits a fullscreen app and returns to the command prompt. Use a numeric delay for a key that stays inside the app. Raw-key bytes are sent atomically so escape-sequence keys such as arrows and function keys arrive intact.

Launch a fullscreen command without waiting immediately for a command prompt:

```text
<command edit notes.txt wait=1>
<delay 1>
<ctrl-s wait=0.5>
<ctrl-q wait=prompt>
```

`<command ...>` appends Enter but uses the requested delay before the next action. `<delay seconds>` inserts an explicit pause. Ordinary command lines retain the existing behavior: send the command, press Enter, then wait for the prompt.

## Script File Naming

Existing files contain historical one-off names. Use the following convention for new and renamed scripts; do not rename unrelated legacy files during an isolated documentation update.

### Input file

```text
<area>-<subject>-<kind>.txt
```

- `area`: `cmdref`, `mode`, `device`, `tutorial`, or `binmode`
- `subject`: stable lowercase command, mode, protocol, device, or feature name
- `kind`: `snip` or `cast`

Examples:

```text
cmdref-usbpd-snip.txt
cmdref-usbpd-cast.txt
mode-i2s-snip.txt
mode-i2s-cast.txt
device-24c02-snip.txt
device-24c02-cast.txt
binmode-bpio2-snip.txt
binmode-bpio2-cast.txt
```

Use lowercase kebab-case for every component. Avoid version numbers unless behavior genuinely differs by hardware revision.

### Capture ID

```text
<area>-<subject>-<scenario>
```

Use descriptive scenario names:

```text
cmdref-usbpd-status
cmdref-usbpd-request-fixed
mode-i2s-setup
mode-i2s-transmit-sine
device-24c02-read-page
binmode-bpio2-request-response
```

A single cast may use:

```text
<area>-<subject>-demo
```

or a more specific scenario:

```text
tutorial-quick-setup
```

Do not include `.html`, `.vt1`, `.json`, `snip`, or `cast` in a capture ID unless the suffix is needed to distinguish identical user scenarios.

## Writing a New Snip Script

Start from a known-safe terminal state, perform hidden setup, capture one result, and restore the device:

```text
m hiz
c
3
1
x
rm bpi2c.bp
m i2c
400
1
W 3.3
P
# cmdref-newcmd-help
newcmd -h
# stop
w
m hiz
```

Snip captures should not contain setup noise unless setup itself is the documented concept. Use separate capture IDs for help, normal operation, destructive confirmation, and errors.

`autosnip.py` disables the toolbar through `c`, exits the menu, and saves `bpconfig.bp` before reading capture commands. The toolbar setup is hidden outside the first capture. The script internally opens the terminal and should be the only serial client.

If a script intentionally formats or replaces internal storage, enter and exit `c` again after that operation to recreate and save `bpconfig.bp`.

## Writing a New Cast Script

Cast scripts are normally one continuous sequence. Put a chapter marker after each meaningful command:

```text
m hiz
rm bpi2c.bp
# mode-example-demo
m i2c # Select I2C mode
400 # Configure 400 kHz
1 # Disable clock stretching
W 3.3 # Power the target at 3.3 V
P # Enable pull-up resistors
scan # Scan the bus
# stop
```

Notice the hidden setup before the capture starts. The cast does not include the menu setup before `# mode-example-demo`, then records the user-visible command sequence with chapter markers.

`autocast.py` enables the toolbar through `c`, exits the menu, and saves `bpconfig.bp` before reading capture commands. The toolbar setup is hidden before the first capture, and the asciinema player represents later VT100 redraws.

## Running the Tools

Run from `docs-hugo/tools/` because the default output paths are relative to the current working directory:

```bash
cd docs-hugo/tools
python autosnip.py -p /dev/ttyUSB0 -i mode-i2s-snip.txt -d
python autocast.py -p /dev/ttyUSB0 -i mode-i2s-cast.txt -d
```

Useful options:

```text
-p, --port       serial port
-b, --baudrate   serial baud rate, default 115200
-i, --input      input text file
-o, --output     output directory
-d, --debug      print serial output and state messages
--toolbar        saved toolbar state before capture: on or off
```

`autosnip.py` defaults to `--toolbar off`; `autocast.py` defaults to `--toolbar on`. This enforces clean static captures and visible live toolbars in casts while still allowing explicit overrides for special scripts.

If `--output` is supplied, include the trailing slash because the tools concatenate the directory and capture ID directly.

Default generated files:

- `autosnip.py`: `docs-hugo/static/snippets/<capture-id>.vt1` and `.html`
- `autocast.py`: `docs-hugo/static/screencast/<capture-id>.json`

Keep the input `.txt`, generated `.vt1`, generated `.html`, and generated `.json` files versioned when they are references used by a documentation page. The `.vt1` file preserves the captured raw VT100 stream and supports regeneration/debugging.

## Embedding Generated Captures

Static snippet:

```go
{{</* termfile source="static/snippets/cmdref-usbpd-status.html" /*/>}}
```

Asciinema recording:

```go
{{</* asciicast src="/screencast/mode-i2s-demo.json" poster="npt:0:14" idleTimeLimit=2 /*/>}}
```

Use the exact capture ID in the generated path. `termfile` uses the static-source path, while `asciicast` uses the public `/screencast/` URL.

Do not hand-write static terminal HTML or JSON if the source command script can regenerate it.

## Safety and Repeatability

Before running a capture:

- Use the firmware build whose behavior is being documented.
- Confirm the board, adapter, mode, target device, and voltage.
- Review every `W`, `P`, erase, write, format, lock, unlock, reset, or destructive command.
- Delete saved settings or stale files only when the script requires a clean state, and understand the effect first.
- Ensure the target is in a state from which the script can run repeatedly.
- Close other terminal software using the serial port.
- Do not place secrets, credentials, or unique device identifiers in capture output.

Cleanup should happen after the final `# stop` unless cleanup output is intentionally documented.

## Validation

After capture:

1. Inspect the generated HTML or JSON for the correct output.
2. Verify no unexpected setup, private data, toolbar redraw, or trailing prompt appears.
3. Run `hugo serve -D` from `docs-hugo/` and inspect every embedding.
4. Confirm screen-reader-visible text and sizing are acceptable.
5. Re-run the input script to prove that setup and cleanup are repeatable.
6. Review `git -C docs-hugo status` for only the expected input, generated output, and page changes.

## Related Documentation

- [user_documentation_guide.md](user_documentation_guide.md) — Public documentation locations and submodule workflow
- [mode_doc_guide.md](mode_doc_guide.md) — Mode and command documentation format
- [documentation.md](../../docs-hugo/content/docs/development/documentation.md) — Hugo-site capture and embedding instructions
- [command-reference.md](../../docs-hugo/content/docs/command-reference.md) — Main public command and protocol reference
