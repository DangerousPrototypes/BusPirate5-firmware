# AI Agent Instructions

<!-- Copyright (c) 2026 Bus Pirate (http://buspirate.com) -->

This repository supports multiple coding agents through shared, tool-independent instructions.

## LLM skills

Before implementing a feature or fixing a subsystem covered by the repository's skills:

1. Read [`skills/README.md`](skills/README.md).
2. Read every matching guide in [`skills/guides/`](skills/guides/).
3. Follow the guide's required registration, validation, safety, and documentation steps.

The guide index covers commands, modes, toolbars, displays, buffered I/O, storage, system monitoring, builds, translations, menus, PIO, boards, BPIO, host tests, user documentation, terminal captures, embedded memory usage, dual-core safety, and debugging. It is the canonical index for Claude, MAI-2, Copilot, and other AI agents; do not use the retired `docs/guides/` location.

## Project instructions

For project architecture, build commands, tests, formatting, and contribution conventions, read:

- [`.github/copilot-instructions.md`](.github/copilot-instructions.md)
- [`docs/guides/contributing.md`](docs/guides/contributing.md)

When tool-specific instructions also apply, follow them together with this file. The most specific instruction wins only where requirements genuinely conflict.
