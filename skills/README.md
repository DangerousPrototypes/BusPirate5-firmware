# LLM Skills

Skill files for AI coding agents (and humans): step-by-step guides that explain how to add features to the Bus Pirate 5/6/7 firmware. When asked to implement something covered below, **read the matching guide first** — it documents the required structure, registration steps, and conventions.

## Agent discovery

- [`AGENTS.md`](../AGENTS.md) is the shared entry point for MAI-2, Copilot CLI, and other coding agents.
- [`CLAUDE.md`](../CLAUDE.md) provides the same repository pointer to Claude Code.
- [`.github/copilot-instructions.md`](../.github/copilot-instructions.md) provides the same pointer to GitHub Copilot.

The table below is the canonical index. The old `docs/guides/` location is retired; only the human-facing `docs/guides/contributing.md` remains there.

## Guides

| Skill | Use when |
|-------|----------|
| [guides/new_command_guide.md](guides/new_command_guide.md) | Adding a new global or mode command (`bp_command_def`, handler, registration) |
| [guides/new_mode_guide.md](guides/new_mode_guide.md) | Adding a new protocol mode (setup wizard, syntax handlers, `modes.c`) |
| [guides/new_toolbar_guide.md](guides/new_toolbar_guide.md) | Creating a bottom-of-screen VT100 toolbar |
| [guides/binary_mode_guide.md](guides/binary_mode_guide.md) | Implementing a binary (USB) mode |
| [guides/display_mode_guide.md](guides/display_mode_guide.md) | Adding an LCD display mode |
| [guides/bio_pin_guide.md](guides/bio_pin_guide.md) | Working with the buffered I/O pin subsystem (claiming, direction, labels) |
| [guides/storage_guide.md](guides/storage_guide.md) | Flash/SD storage and mode config persistence (`.bp` files) |
| [guides/system_monitor_guide.md](guides/system_monitor_guide.md) | Voltage, ADC, and PSU monitoring |
| [guides/build_system_guide.md](guides/build_system_guide.md) | CMake build system, platform targets, feature flags |
| [guides/translation_guide.md](guides/translation_guide.md) | Adding user-facing strings (`T_*` IDs, `en-us.h`, `json2h.py`) |
| [guides/vt100_menu_guide.md](guides/vt100_menu_guide.md) | Building interactive VT100 menus |
| [guides/pio_guide.md](guides/pio_guide.md) | Writing and integrating RP2040/RP2350 PIO programs (`.pio` files, CMake, SM claiming, cleanup) |
| [guides/new_board_guide.md](guides/new_board_guide.md) | Adding a new board variant / hardware revision (board header, platform files, CMake target) |
| [guides/bpio_protocol_guide.md](guides/bpio_protocol_guide.md) | Extending the BPIO FlatBuffers binary protocol (`bpio.fbs`, flatcc, handlers, Python client) |
| [guides/host_testing_guide.md](guides/host_testing_guide.md) | Writing and running host-side unit tests (`tests/`, stubs, harness patterns) |
| [guides/mode_doc_guide.md](guides/mode_doc_guide.md) | Writing user-facing mode/command docs (house format, Hugo/Lotus Docs-safe markdown, `docs-hugo/` site submodule) |
| [guides/user_documentation_guide.md](guides/user_documentation_guide.md) | Updating the public Hugo/Lotus Docs site in the `docs-hugo/` submodule (command/protocol reference and binmode pages) |
| [guides/terminal_capture_guide.md](guides/terminal_capture_guide.md) | Generating autosnip/autocast command files and VT100 captures for new or changed commands and modes |
| [guides/embedded_memory_guide.md](guides/embedded_memory_guide.md) | Choosing variable scope and lifetime, keeping large data off the stack, and packing persistent boolean state |
| [guides/dual_core_safety_guide.md](guides/dual_core_safety_guide.md) | Core-safe code rules (SPSC queues, SPI mutex, LCD lockout, shared state) |
| [guides/debugging_guide.md](guides/debugging_guide.md) | Debugging workflows (RTT over SWD, debug macros, flashing loop, crash capture) |

## Related documentation

- [docs/api/](../docs/api/) — `bp_cmd` parsing/prompting API references and patterns cookbook
- [docs/architecture/](../docs/architecture/) — dual-core, board abstraction, syntax bytecode, USB internals
- [docs/testing/](../docs/testing/) — host-side unit testing and HIL test rig
- [.github/prompts/](../.github/prompts/) — one-off migration/analysis prompts
