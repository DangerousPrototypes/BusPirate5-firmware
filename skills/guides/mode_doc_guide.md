# Writing Mode and Command Documentation

> A guide to writing user-facing documentation for a Bus Pirate mode or command, matching the established house format.  
> Reference docs: [`src/mode/infrared.md`](../../src/mode/infrared.md), [`src/mode/i2s.md`](../../src/mode/i2s.md), [`src/commands/global/nand.md`](../../src/commands/global/nand.md)

---

## Overview

Every mode and every non-trivial command gets a Markdown document that lives **next to its implementation**:

| Doc type | Location | Example |
|----------|----------|---------|
| Mode doc | `src/mode/<mode>.md` | `src/mode/infrared.md` |
| Command doc | `src/commands/<group>/<command>.md` | `src/commands/global/nand.md` |

These files are rendered on GitHub today and may be used as source material for the **Hugo (Lotus Docs theme)** documentation site in the `docs-hugo/` git submodule ([BusPirate-docs-hugo](https://github.com/DangerousPrototypes/BusPirate-docs-hugo), published at [docs.buspirate.com](https://docs.buspirate.com)). Everything written in these implementation-adjacent files must remain Hugo-safe — see [Hugo / Lotus Docs constraints](#hugo--lotus-docs-constraints). For authoritative public-site updates, command-reference locations, binmode page locations, and the submodule workflow, read [user_documentation_guide.md](user_documentation_guide.md).

The documentation is **reference material**, not a tutorial: dense tables, exact ranges and defaults, real terminal transcripts, and short factual prose. Read the three reference docs above in full before writing — they *are* the house format.

---

## Step 1: Gather Accurate Content From Source

Never write docs from memory or guesswork. Every flag, range, default, pin, and output format must be verified against the code.

### Synopsis and flags — `bp_command_def_t`

The mode's setup definition (or the command's definition) is the single source of truth for the synopsis line and the flags table. Find it in the mode/command `.c` file:

```c
static const bp_command_opt_t i2s_setup_opts[] = {
    { 'f', "freq",     BP_ARG_REQUIRED, T_I2S_FREQ_MENU },
    ...
    { 0 }
};
const bp_command_def_t i2s_setup_def = { ... };
```

Extract from it:

- **Short and long flag names** (`-f` / `--freq`) → first two table columns.
- **Argument presence** (`BP_ARG_REQUIRED` / `BP_ARG_NONE`) → the Argument column (use `—` for flags without arguments).
- **Validation constraints** (`bp_val_constraint_t` ranges and choice lists) → exact ranges and allowed values in the Description column.
- **Defaults** — follow the handler code (`bp_cmd_flag()` fallbacks, config struct initializers) to find what is used when a flag is omitted.
- **Actions/subcommands** (`bp_command_action_t[]`) → the Subcommands table of a command doc.
- The `usage[]` string array gives the author's intended synopsis — verify it against the opts table; the code wins on conflicts.

### Pins table — pin claiming calls

Search the mode's `protocol_setup_exc()` / setup function for pin claims:

```c
system_bio_update_purpose_and_label(true, BIO1, BP_PIN_MODE, pin_labels[1]);
```

Cross-reference the `pin_labels[]` array for the on-screen label, and the PIO/SDK configuration for direction (in/out). Only claimed pins appear in the Pins table; note any internal-use pins the user must not connect (see BIO0 in `infrared.md`).

### Saved settings file

Modes that persist setup call `storage_save_mode("bpXXX.bp", ...)` / `storage_load_mode(...)`. Mention the file by name in the paragraph after the synopsis, e.g.:

> With no flags, the interactive setup menu is shown (with the option to reuse the settings saved in `bpi2s.bp`).

### User-visible strings — `src/translation/en-us.h`

Help text, menu prompts, and error messages are translation strings (`T_*` macros). Quote the English (`en-us.h`) text when documenting prompts and errors so the doc matches what the user actually sees.

### Real hardware output

Worked examples should show **real terminal transcripts** captured from hardware whenever possible (e.g. the aIR packet and NEC decode examples in `infrared.md`). If hardware isn't available, derive the exact output format from the `printf` calls in the source and mark anything unverified for review.

---

## Step 2: The Document Skeleton

All three reference docs share one recurring skeleton. Sections appear in this order; omit sections that don't apply, don't invent new top-level ones without good reason.

| Section | Mode doc | Command doc | Content |
|---------|:--------:|:-----------:|---------|
| H1 title | `` # `NAME` mode `` | `` # `name` command `` | Mode names uppercase (`` `I2S` ``), command names lowercase (`` `nand` ``), always in backticks. |
| Summary paragraph | yes | yes | One paragraph directly under the H1 (no heading): what it does, key hardware, supported variants. Bold key terms. |
| `## Synopsis` | yes | yes | One fenced usage line. Modes start with `m <mode>`; commands with the command name. Followed by a short paragraph on no-flag behavior and the saved-settings file. |
| `## Setup flags` / `## Flags` | `Setup flags` | `Flags` | Flags table (format below). |
| `## Subcommands` | if any | if any | Table: Subcommand / (preconditions) / Description. |
| `## Pins` | yes | rarely | Pins table (format below). |
| Protocol / behavior sections | as needed | as needed | e.g. `## Protocols at a glance`, `## Bus format`, `## Bus syntax`, per-protocol `### Receiving` / `### Sending` with bit-field tables. |
| `## Mode commands` | if any | — | Overview table, then one `### `command`` subsection per command with its own synopsis, flags table, and goal/command table. |
| `## Examples` | yes | yes | Goal/Command table near the end. |
| `## Notes` | optional | optional | Bulleted caveats and gotchas. |

### Flags table format

Exactly these columns, with short flags and arguments center-aligned:

```markdown
| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| `-p` | `--protocol` | `raw\|nec\|rc5` | IR protocol. Default `raw`. |
| `-h` | `--help` | — | Show auto-generated help. |
```

- **Escape pipes** in alternatives inside table cells: `` `raw\|nec\|rc5` ``. An unescaped `|` breaks the table.
- Use `—` (em dash) for empty Argument cells.
- State the **range and default** in the Description: "20–60 kHz, default 38."
- Always include the `-h` / `--help` row.

### Pins table format

```markdown
| Pin | Label | Direction | Function |
|-----|-------|:---------:|----------|
| BIO4 | `IRTX` | out | IR LED transmitter. |
| BIO1 | `LERN` | in | 20–60 kHz learner. |
```

Label is the on-screen pin label in backticks (`—` if none); Direction is `in` or `out`, center-aligned.

### Examples table format

```markdown
| Goal | Command |
|------|---------|
| NEC mode, default sensor | `m infrared -p nec` |
| Record a remote to a file | `irrx -f remote.air` |
```

### Tone and tense

- Present tense, active voice: "Plays a full-scale sine", "Frames with invalid encoding are silently dropped."
- Imperative only for user instructions: "Press the button to abort."
- No marketing language, no first person, no filler. Every sentence carries a fact.
- Bold for emphasis on key words (**RAW**, **destructive**, **controller**); backticks for every flag, command, filename, pin label, and literal value.
- Use real units and symbols: µs, kHz, dB; en dashes in ranges (1–65535).
- Warn plainly about destructive or surprising behavior: "**Destructive** write / GC / verify stress test … Destroys all data — run `format` afterwards."

---

## Hugo / Lotus Docs Constraints

In-repo docs (`src/mode/*.md`, `src/commands/**/*.md`) are published with Hugo + Lotus Docs but must stay GitHub-renderable too. Rules:

- **Pure CommonMark + GFM tables only. No raw HTML.** No `<br>`, `<sup>`, `<details>`, or HTML comments for content.
- **No Hugo front matter in in-repo docs.** The H1 is the title source; TOML front matter is added when the page moves into the docs site.
- **Never write unescaped `{{` … `}}` in prose.** Goldmark treats shortcode-looking text as a shortcode and the build fails. If you must show such text (e.g. template examples), put it inside a fenced code block, which is safe.
- **No angle-bracket autolinks** (`<https://example.com>`). Use `[text](url)` links instead.
- Lotus Docs has admonition shortcodes, but they don't render on GitHub — use blockquote-style notes for now:

  ```markdown
  > **Note:** The clock only runs while audio is being sent.
  ```

- Relative links to sibling docs (`[flash](flash.md)`) are fine; they survive the move to the docs site better than absolute repo paths.
- Keep one H1 per file; start sections at `##`.

---

## The Docs Site (`docs-hugo/` Submodule)

The documentation site is a separate repository ([BusPirate-docs-hugo](https://github.com/DangerousPrototypes/BusPirate-docs-hugo)) checked out as a git submodule at `docs-hugo/`:

```bash
git submodule update --init --recursive docs-hugo  # first checkout
cd docs-hugo && hugo serve -D                      # live preview
```

Local preview needs **git**, **Go ≥ 1.21**, and **Hugo ≥ 0.140.0 (extended)**; Hugo fetches the Lotus Docs theme as a Go module on first run.

### Layout

| Path | Content |
|------|---------|
| `content/docs/<section>/` | Site pages, one directory per sidebar section: `command-reference.md`, `devices/`, `binmode-reference/`, `tutorial-basics/`, `hardware/`, `software/`, `logic-analyzer/`, `development/`, `overview/`, … |
| `static/snippets/` | HTML terminal captures generated by `tools/autosnip.py` |
| `static/screencast/` | asciinema recordings generated by `tools/autocast.py` |
| `tools/` | `autosnip.py` / `autocast.py` capture scripts plus their per-page command scripts |
| `_common/` | Markdown fragments shared across pages (footer, license, other-commands blurb) |

Read [terminal_capture_guide.md](terminal_capture_guide.md) before creating or updating the command files used by `autosnip.py` and `autocast.py`.

### Front matter

Every site page starts with TOML front matter — `title` (page/sidebar title) and `weight` (sidebar order, lower sorts first, keep the section's numbering scheme):

```markdown
+++
weight = 40904
title = 'IR Remote Control INFRARED'
+++
```

### Shortcodes

Site pages may use the site's shortcodes (never use these in the in-repo `src/**/*.md` docs — they don't render on GitHub):

| Shortcode | Purpose |
|-----------|---------|
| `term` | Styled terminal window around inline (HTML-colored) content: `{{< term "Bus Pirate [/dev/ttyS0]" >}}…{{< /term >}}`. |
| `termfile` | Terminal window fed from an autosnip capture: `{{< termfile source="static/snippets/<name>.html" >}}`. |
| `asciicast` | Embedded asciinema player: `{{< asciicast src="/screencast/<name>.json" poster="npt:0:14" idleTimeLimit=2 >}}`. |
| `alert` | Admonition box: `{{% alert context="info" %}}…{{% /alert %}}` (`info`, `warning`, `danger`). |
| `tabs` / `tab` | Tabbed content: `{{< tabs tabTotal="2" >}}{{% tab tabName="Linux" %}}…{{% /tab %}}{{< /tabs >}}`. |
| `relref` | Internal links that survive reorganization: `[text]({{< relref "/docs/downloads" >}})`. |

### Terminal captures: autosnip / autocast

Don't paste terminal output by hand and don't use screenshots — capture from real hardware with the scripts in `docs-hugo/tools/`. Both use the same script format: one Bus Pirate command per line; `# <name>` starts a capture (file name without extension), `# stop` ends it; lines outside the markers set up the scene but aren't recorded.

- `python autosnip.py -p <port> -i commands.txt -d` → static captures saved as `static/snippets/<name>.html` (+ `.vt1`), embedded with `termfile`. Disable the Bus Pirate toolbar first (`c` → ANSI toolbar mode → Disable), or the redraws pollute the capture.
- `python autocast.py -p <port> -i commands.txt -d` → asciinema recordings saved in `static/screencast/`, embedded with `asciicast`. Text after `#` on a command line becomes a chapter marker — add markers for major steps. Leave the toolbar enabled.

Full workflow: `docs-hugo/content/docs/development/documentation.md` (rendered at [Writing Documentation](https://docs.buspirate.com/docs/development/documentation/)).

---

## Mode Doc Template

Copy-paste skeleton for `src/mode/<mode>.md`:

```markdown
# `MYMODE` mode

One-paragraph summary: what the mode does, the role the Bus Pirate plays,
typical target hardware, supported **protocols** or variants.

## Synopsis

    m mymode [-f <Hz>] [-x a|b|c] [-h]

With no flags, the interactive setup menu is shown (with the option to reuse
the settings saved in `bpmymode.bp`). If `-f` is given, setup runs without
prompts and any missing flag uses its default.

## Setup flags

| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| `-f` | `--freq` | `<Hz>` | Frequency, MIN–MAX Hz, default DEFAULT. |
| `-x` | `--xopt` | `a\|b\|c` | What it selects. Default `a`. |
| `-h` | `--help` | — | Show auto-generated help for the mode setup flags. |

## Pins

| Pin | Label | Direction | Function |
|-----|-------|:---------:|----------|
| BIO0 | `LBL` | out | What the pin does. |

## Bus syntax

| Syntax | Action |
|--------|--------|
| `[` / `{` | What start does. |
| `]` / `}` | What stop does. |
| write (e.g. `0x55`) | What a bus write sends. |
| `r` | What a read returns. |

## Mode commands

| Command | Description |
|---------|-------------|
| `mycmd` | One-line description. |

### `mycmd`

    mycmd [-f <file>] [-h]

| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| `-f` | `--file` | `<file>` | What the file is for (8.3 filename). |
| `-h` | `--help` | — | Show help. |

| Goal | Command |
|------|---------|
| Typical use | `mycmd -f example.bin` |

## Examples

| Goal | Command |
|------|---------|
| Enter the mode with the setup menu | `m mymode` |
| Enter the mode at 1 MHz | `m mymode -f 1000000` |
```

---

## Command Doc Template

Copy-paste skeleton for `src/commands/<group>/<command>.md`:

```markdown
# `mycmd` command

One-paragraph summary: what the command does, which hardware or mode it
requires (e.g. `BP_HW_STORAGE_NAND`, SPI mode only).

## Synopsis

    mycmd [sub1|sub2] [-i <count>] [-y] [-h]

If no subcommand is given, `sub1` is run.

## Subcommands

| Subcommand | Description |
|------------|-------------|
| `sub1` | What it does. Default when no subcommand is given. |
| `sub2` | **Destructive** action — what it destroys and how to recover. |

## Flags

| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| `-i` | `--iterations` | `<count>` | Range MIN–MAX, default DEFAULT. |
| `-y` | `--yes` | — | Skip the confirmation prompt for destructive actions. |
| `-h` | `--help` | — | Show auto-generated help (usage, flags, and subcommands). |

Flags accept any of these syntaxes: `-i 4`, `-i=4`, `--iterations 4`, `--iterations=4`.

## Examples

| Goal | Command |
|------|---------|
| Typical use | `mycmd sub1` |
| Destructive run without the prompt | `mycmd sub2 -y` |

## Notes

- Caveats, preconditions, and recovery steps.
```

---

## Checklist

- [ ] Read the implementation: `bp_command_def_t`, opts table, constraints, handler defaults
- [ ] Verify pins against `system_bio_update_purpose_and_label()` calls and `pin_labels[]`
- [ ] Note the saved-settings file name (`bpXXX.bp`) if the mode persists setup
- [ ] Quote prompts/errors from `src/translation/en-us.h`, not from memory
- [ ] Capture example output on real hardware, or derive it exactly from the source
- [ ] H1 matches the house pattern; sections follow the skeleton order
- [ ] All table pipes in alternatives escaped (`a\|b\|c`); `—` for empty cells
- [ ] Ranges, defaults, and units stated for every flag
- [ ] No raw HTML, no front matter, no unescaped `{{ }}`, no angle-bracket autolinks (in-repo docs)
- [ ] File saved next to the implementation (`src/mode/<mode>.md` or `src/commands/<group>/<command>.md`)
- [ ] Docs-site pages only: TOML front matter with `title` and `weight`; terminal output captured with autosnip/autocast, not pasted by hand

---

## Related Documentation

- [infrared.md](../../src/mode/infrared.md) — Reference mode doc: multi-protocol mode with mode commands
- [i2s.md](../../src/mode/i2s.md) — Reference mode doc: bus format tables, no-op bus syntax, saved settings
- [nand.md](../../src/commands/global/nand.md) — Reference command doc: subcommands, destructive-action warnings
- [new_command_guide.md](new_command_guide.md) — How `bp_command_def_t`, opts, and actions are defined in code
- [new_mode_guide.md](new_mode_guide.md) — Mode implementation structure (setup, syntax handlers, modes.c)
- [translation_guide.md](translation_guide.md) — The `T_*` translation string system
- [user_documentation_guide.md](user_documentation_guide.md) — Where public command, protocol, and binmode documentation lives in the `docs-hugo/` submodule
- [terminal_capture_guide.md](terminal_capture_guide.md) — Creating autosnip/autocast scripts and generated VT100 captures
- [docs-hugo/](../../docs-hugo/) — The documentation site submodule (Hugo + Lotus Docs, published at [docs.buspirate.com](https://docs.buspirate.com))
- [documentation.md](../../docs-hugo/content/docs/development/documentation.md) — The site's own writing-documentation guide (autosnip/autocast, Hugo setup)
