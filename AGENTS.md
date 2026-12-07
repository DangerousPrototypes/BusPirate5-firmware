# AI Agent Instructions

<!-- Copyright (c) 2026 Bus Pirate (http://buspirate.com) -->

This repository supports multiple coding agents through shared, tool-independent instructions.

## Mandatory embedded-memory rules

Bus Pirate firmware has limited SRAM and a fixed embedded stack. Before creating any variable with persistent or large storage, read [`skills/guides/embedded_memory_guide.md`](skills/guides/embedded_memory_guide.md).

- Default to the narrowest lifetime: pass or register value → stack-local automatic → caller-owned context → persistent subsystem state.
- Do **not** add global, file-scope `static`, or function-scope `static` variables when the value can remain on the stack for the calling function. Unnecessary persistent variables are PR rejection criteria.
- Do not move large variables into `main()` or a long-lived loop's stack merely to hide persistent allocation; variables over roughly 512 bytes require explicit stack-depth review.
- Pass large structures/buffers by `const` pointer or pointer; do not copy them by value.
- If multiple persistent boolean states belong to one subsystem, pack them as named bits in a `uint32_t` flag word. Multiple persistent booleans that can be represented as flags are PR rejection criteria.
- Persistent storage is justified only by a proven lifetime, ISR/callback, cross-call, or cross-core requirement, and that ownership/synchronization must be documented.

PRs that introduce avoidable global/`static` storage or separate persistent booleans for flag-like state must be revised before approval.

## Skills and references

Before implementing a feature or fixing a subsystem covered by the repository's skills:

1. Read [`skills/README.md`](skills/README.md).
2. Read every matching guide in [`skills/guides/`](skills/guides/).
3. Consult matching exact API/architecture material in [`skills/references/`](skills/references/).
4. Follow the guide's required registration, validation, safety, and documentation steps.

`skills/README.md` is the canonical index for Claude, MAI-2, Copilot, and other coding agents. Do not use retired `docs/analysis/`, `docs/meta/`, `docs/api/`, `docs/architecture/`, or `docs/guides/*_guide.md` paths.

## Project instructions

For project architecture, build commands, tests, formatting, and contribution conventions, read:

- [`.github/copilot-instructions.md`](.github/copilot-instructions.md)
- [`docs/guides/contributing.md`](docs/guides/contributing.md)

When tool-specific instructions also apply, follow them together with this file. The most specific instruction wins only where requirements genuinely conflict.
