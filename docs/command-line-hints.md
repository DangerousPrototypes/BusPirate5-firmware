# Command line hints and autocompletion

The Bus Pirate command line suggests commands, subcommands, and flags as you type (**hints**) and completes them with **Tab** (**autocompletion**). Both work for global commands and for commands of the current mode.

> Only commands migrated to the `bp_command_def` system support hints and completion. Legacy commands still work but show no suggestions.

## Hints (ghost text)

As you type, a dimmed suggestion appears to the right of the cursor. Hints are display-only: they show what comes next but are not inserted. Type the text yourself or press **Tab** to complete it.

| You type | Hint shown | Meaning |
|----------|------------|---------|
| `log` | `ic` | Rest of a matching command name |
| `logic` | ` start` | First subcommand (or first positional argument, such as `<file>`) |
| `logic sh` | `ow` | Rest of a matching subcommand (case-insensitive) |
| `logic -` | `i` | First short flag (plus `<arg>` if it takes one) |
| `logic -o` | ` <rate>` | Argument the flag expects |
| `logic --` | `info` | First long flag (plus `<arg>` if it takes one) |
| `logic --fr` | `equency <freq>` | Rest of a matching long flag and its argument |
| `logic --frequency` | ` <freq>` | Argument the long flag expects |
| `cmd ` *(with positional args)* | ` <name>` or ` [name]` | Next positional argument: `<required>`, `[optional]` |

If a command has no flags, `-` hints `h` and `--` hints `help`.

## Autocompletion (Tab)

Press **Tab** to replace the word under the cursor with a completion.

| Key | Action |
|-----|--------|
| **Tab** | Show the first completion. Press again to cycle through the rest; after the last one, the original text returns (with a beep). |
| **Esc** | Cancel and restore the original text. |
| Any other key | Accept the shown completion, then process the key normally. |

What gets completed depends on the word being typed:

| Word being typed | Completes to |
|------------------|--------------|
| First word | Matching command names |
| A word not starting with `-` | Matching subcommands |
| `-` or `-x` | Short flags (`-i`, `-o`, `-f`, …) plus `-h` |
| `--` or `--xxx` | Matching long flags (`--info`, `--oversample`, …) plus `--help` |

Example: `logic s` + **Tab** → `logic start`, **Tab** → `logic stop`, **Tab** → `logic show`, **Tab** → `logic s` (original).

If nothing matches, Tab does nothing (no literal tab is inserted).

## Flags

Every flag has a short form and usually a long form. They accept these argument syntaxes:

| Syntax | Example |
|--------|---------|
| `-f value` | `-o 8` |
| `--long value` | `--oversample 8` |
| `--long=value` | `--oversample=8` |

- Short flags are case-insensitive: `-o` and `-O` are the same flag.
- Long flag names are case-sensitive.
- `-h` / `--help` is available on every command and shows its usage, flags, and subcommands.

## Subcommand-specific flags

Some commands use different flags for each subcommand. Once a subcommand is fully typed and followed by a space, hints and completion switch to that subcommand's flags; for example, after `cmd verb `, the hint shows that subcommand's first flag (` -x <arg>`).

## Notes

- Hints and completion are disabled in simple terminal mode.
- Developer details on how hints and completion are generated are in [bp_cmd Linenoise Integration](api/bp_cmd_linenoise.md).
