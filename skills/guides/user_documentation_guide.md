# Updating the User Documentation Site

<!-- Copyright (c) 2026 Bus Pirate (http://buspirate.com) -->

> A guide to updating the human-readable Bus Pirate documentation site at [docs.buspirate.com](https://docs.buspirate.com/).

---

## Source of Truth

The public, human-readable documentation lives in the `docs-hugo/` directory. It is a separate Git repository included in the firmware repository as the `docs-hugo` submodule:

- Repository: [BusPirate-docs-hugo](https://github.com/DangerousPrototypes/BusPirate-docs-hugo)
- Site root: `docs-hugo/`
- Content root: `docs-hugo/content/docs/`
- Generator: [Hugo](https://gohugo.io/)
- Theme: [Lotus Docs](https://lotusdocs.dev/)

Implementation-adjacent files such as `src/mode/*.md` and `src/commands/**/*.md` are not the complete public documentation site. They may be useful references, but update the corresponding page under `docs-hugo/content/docs/` when a user-visible feature, command, protocol, example, workflow, or warning changes.

## Activate the Documentation Submodule

Do this before inspecting or editing public documentation:

```bash
git submodule update --init --recursive docs-hugo
```

Confirm that `docs-hugo/` contains the site files and is its own Git worktree:

```bash
git -C docs-hugo status
test -f docs-hugo/content/docs/command-reference.md
```

Do not copy the documentation repository into `docs/`. Treat `docs-hugo/` as the active checkout and preserve its separate Git history.

## Where to Update User Documentation

### Commands and bus protocols

All user-facing terminal commands and serial bus modes/protocols are documented in:

- `docs-hugo/content/docs/command-reference.md`

This single page contains the global commands, utilities, disk commands, scripting commands, bus syntax, and supported protocol sections. When code changes one of these, search this file for the command or protocol name and update every affected synopsis, option, default, pin table, warning, capture, and example.

Examples:

- A global or mode-specific command: find its heading in `command-reference.md`.
- A protocol mode such as I2C, SPI, UART, 1-Wire, infrared, or JTAG: update that protocol's section in `command-reference.md`.
- A bus syntax change: update the relevant "Bus commands" section in `command-reference.md`.

### Binary modes and protocols

Binary-mode user documentation is split into individual protocol pages under:

- `docs-hugo/content/docs/binmode-reference/`

Current protocol pages include:

| Public documentation | Content |
|---------------------|---------|
| `protocol-air.md` | aIR AnalysIR receive/transmit protocol |
| `protocol-bpio2.md` | BPIO2 FlatBuffers interface |
| `protocol-faladata.md` | Follow-Along Logic Analyzer data protocol |
| `protocol-spi-legacy.md` | Legacy raw SPI protocol used by Flashrom and AVRdude |
| `protocol-sump.md` | SUMP logic-analyzer protocol |
| `led-documentation.md` | LED binary-mode documentation |
| `_index.md` | Binmode section landing page |

When adding a binary mode or binary protocol, add or update its matching page in `binmode-reference/` and update `_index.md` only when the section metadata or navigation needs to change. Use a unique `weight` and keep the TOML front matter valid.

### Other user topics

Documentation for tutorials, devices, hardware, software integrations, and logic analyzers lives in sibling directories below `docs-hugo/content/docs/`. Do not put those pages into `command-reference.md` unless they directly describe command-line or protocol behavior.

## Verify Content Against Firmware

Before editing, check the firmware implementation and the existing site page:

1. Verify command flags, actions, argument constraints, ranges, and defaults from the `bp_command_def_t` and handler.
2. Verify protocol setup, pin assignments, saved settings, and limitations from the mode source and board/platform definitions.
3. Verify binary-mode requests, responses, framing, and version compatibility from the binmode implementation and schema.
4. Update terminal captures or screencasts when visible output changes.
5. Remove obsolete descriptions rather than documenting both old and new behavior.

Do not infer user behavior solely from a guide or an old screenshot. Firmware source wins when prose and implementation disagree.

## Hugo and Lotus Docs Conventions

Site pages use TOML front matter and may use Hugo/Lotus Docs shortcodes:

```markdown
+++
weight = 80510
title = 'Protocol Name'
+++
```

Use the established page's structure and `weight` range. Common site shortcodes include `term`, `termfile`, `asciicast`, `alert`, and `relref`; examples are documented in `docs-hugo/content/docs/development/documentation.md`.

Do not paste terminal output when an autosnip or autocast capture should be used. Capture inputs and tools live in `docs-hugo/tools/`; generated captures live below `docs-hugo/static/`.

When creating or updating terminal captures, read [terminal_capture_guide.md](terminal_capture_guide.md). It documents the autosnip/autocast script language, output locations, and naming convention.

## Preview and Validation

From the documentation checkout:

```bash
cd docs-hugo
hugo serve -D
```

The local site is served at `http://localhost:1313`. Hugo requires Go 1.21 or newer and Hugo Extended 0.140.0 or newer. Hugo downloads the Lotus Docs theme through the module entry in `docs-hugo/hugo.toml`.

Before finishing:

- Run the Hugo build/preview and fix broken shortcodes or links.
- Check the rendered page on desktop and narrow layouts.
- Verify headings, tables, front matter, captures, and internal links.
- Check that only intended files changed inside the submodule.
- Review the documentation change separately from firmware changes.

## Git Submodule Workflow

`docs-hugo/` is a nested repository. Changes made there are not stored directly in the firmware repository:

1. Commit the documentation change in `docs-hugo/`.
2. Return to the firmware repository root.
3. Confirm that the `docs-hugo` submodule pointer changed.
4. Include the updated submodule pointer with the firmware change when required.

Do not silently reset, discard, or overwrite the submodule's existing branch or uncommitted work.

## Related Documentation

- [mode_doc_guide.md](mode_doc_guide.md) — House format for implementation-adjacent mode and command Markdown
- [terminal_capture_guide.md](terminal_capture_guide.md) — Generating autosnip and autocast scripts for commands and modes
- [documentation.md](../../docs-hugo/content/docs/development/documentation.md) — Site-specific Hugo, autosnip, and autocast workflow
- [command-reference.md](../../docs-hugo/content/docs/command-reference.md) — Public commands and protocol documentation
- [binmode-reference/](../../docs-hugo/content/docs/binmode-reference/) — Public binary-mode protocol pages
