# Bus Pirate Skills

Canonical repository guidance for AI coding agents and human contributors working on Bus Pirate firmware.

Before editing a covered subsystem, read every matching guide in `guides/`, then consult `references/` for exact API, type, and architecture details.

## Agent discovery

- [`AGENTS.md`](../AGENTS.md) is the shared entry point for MAI-2, Copilot CLI, and other coding agents.
- [`CLAUDE.md`](../CLAUDE.md) provides the same repository pointer to Claude Code.
- [`.github/copilot-instructions.md`](../.github/copilot-instructions.md) provides the same pointer to GitHub Copilot.

This file is the canonical index. The old `docs/guides/` location is retired; `docs/guides/contributing.md` is contributor/legal guidance, not a skill.

## Mandatory memory review

Before every firmware pull request, apply [embedded_memory_guide.md](guides/embedded_memory_guide.md):

- Use stack-local automatic storage for function-lifetime values.
- Reject unnecessary global, file-scope `static`, or function-scope `static` variables.
- Review individual stack objects around 512 bytes and avoid long-lived `main()`/loop locals.
- Pass large data by pointer.
- Pack related persistent booleans into named `uint32_t` flag bits.

Avoidable persistent variables and separate persistent boolean flags are review blockers.

## Workflow guides

| Skill | Use when |
|-------|----------|
| [guides/new_command_guide.md](guides/new_command_guide.md) | Adding a new global or mode command (`bp_command_def`, handler, registration) |
| [guides/new_mode_guide.md](guides/new_mode_guide.md) | Adding a new protocol mode (setup wizard, syntax handlers, `modes.c`) |
| [guides/new_board_guide.md](guides/new_board_guide.md) | Adding a new board variant or hardware revision |
| [guides/build_system_guide.md](guides/build_system_guide.md) | Changing CMake targets, platform selection, feature flags, or build integration |
| [guides/host_testing_guide.md](guides/host_testing_guide.md) | Writing and running host-side unit tests |
| [guides/binary_mode_guide.md](guides/binary_mode_guide.md) | Implementing a binary USB mode |
| [guides/bpio_protocol_guide.md](guides/bpio_protocol_guide.md) | Extending the BPIO FlatBuffers protocol or generated client |
| [guides/display_mode_guide.md](guides/display_mode_guide.md) | Adding an LCD display mode |
| [guides/fullscreen_ui_guide.md](guides/fullscreen_ui_guide.md) | Building fullscreen terminal UIs with `ui_app`, menus, config bars, popups, file picker, and memory GUI |
| [guides/new_toolbar_guide.md](guides/new_toolbar_guide.md) | Creating a bottom-of-screen VT100 toolbar |
| [guides/vt100_keys_guide.md](guides/vt100_keys_guide.md) | Decoding terminal keys with `vt100_keys`, pushback, CSI/SS3 lookup, menus, editors, and toolbar focus |
| [guides/vt100_menu_guide.md](guides/vt100_menu_guide.md) | Building interactive VT100 menus |
| [guides/bio_pin_guide.md](guides/bio_pin_guide.md) | Claiming, configuring, labeling, and reading BIO pins |
| [guides/pio_guide.md](guides/pio_guide.md) | Writing and integrating RP2040/RP2350 PIO programs (`.pio` files, CMake, SM claiming, cleanup) |
| [guides/storage_guide.md](guides/storage_guide.md) | Flash/SD storage and mode config persistence |
| [guides/system_monitor_guide.md](guides/system_monitor_guide.md) | Voltage, ADC, current, and PSU monitoring |
| [guides/translation_guide.md](guides/translation_guide.md) | Adding translated user-facing strings |
| [guides/embedded_memory_guide.md](guides/embedded_memory_guide.md) | Choosing variable lifetime, stack storage, caller buffers, and packed flags |
| [guides/dual_core_safety_guide.md](guides/dual_core_safety_guide.md) | Core-safe queues, locks, shared peripherals, and terminal output |
| [guides/debugging_guide.md](guides/debugging_guide.md) | RTT, debug UART, flashing, assertions, and crash investigation |

## Documentation workflows

| Skill | Use when |
|-------|----------|
| [guides/mode_doc_guide.md](guides/mode_doc_guide.md) | Writing user-facing mode/command docs (house format, Hugo/Lotus Docs-safe markdown, `docs-hugo/` site submodule) |
| [guides/user_documentation_guide.md](guides/user_documentation_guide.md) | Updating the public Hugo/Lotus Docs site in the `docs-hugo/` submodule (command/protocol reference and binmode pages) |
| [guides/terminal_capture_guide.md](guides/terminal_capture_guide.md) | Generating autosnip/autocast command files and VT100 captures for new or changed commands and modes |

## References

| Reference | Contents |
|-----------|----------|
| [references/bp_cmd/README.md](references/bp_cmd/README.md) | `bp_cmd` reference index |
| [references/bp_cmd/data_types.md](references/bp_cmd/data_types.md) | Command, option, positional, action, constraint, and status types |
| [references/bp_cmd/parsing_api.md](references/bp_cmd/parsing_api.md) | Action, flag, positional, remainder, and help APIs |
| [references/bp_cmd/prompting.md](references/bp_cmd/prompting.md) | Numeric/choice prompts and CLI/interactive fallback |
| [references/bp_cmd/linenoise.md](references/bp_cmd/linenoise.md) | Ghost hints, completion, and mode sub-definitions |
| [references/bp_cmd/patterns.md](references/bp_cmd/patterns.md) | Reusable command and mode implementation patterns |

- [references/syntax_bytecode.md](references/syntax_bytecode.md) — Compile, execute, and display bytecode pipeline
- [references/board_abstraction.md](references/board_abstraction.md) — Board/platform headers and hardware feature cascade
- [references/dual_core.md](references/dual_core.md) — Core responsibilities, queues, and memory ordering
- [references/usb_communication.md](references/usb_communication.md) — USB interfaces and Core 0/Core 1 transport
- [references/system_config.md](references/system_config.md) — Global runtime state and configuration fields
- [references/error_handling.md](references/error_handling.md) — Command, bytecode, parser, and FatFS error conventions

## Related documentation

- [docs/guides/contributing.md](../docs/guides/contributing.md) — Contributor and copyright rules
