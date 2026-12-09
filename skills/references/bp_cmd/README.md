# `bp_cmd` Reference

`bp_cmd` is the unified Bus Pirate command definition system for actions, flags, positionals, validation, prompts, help, hints, and tab completion.

## Read in this order

| Reference | Use when |
|-----------|----------|
| [data_types.md](data_types.md) | Defining command, option, positional, action, choice, constraint, or return types |
| [parsing_api.md](parsing_api.md) | Reading actions, flags, positionals, remainder text, or displaying help |
| [prompting.md](prompting.md) | Supporting both direct command-line values and interactive fallback prompts |
| [linenoise.md](linenoise.md) | Understanding ghost-text hints, completion, and mode sub-definition lookup |
| [patterns.md](patterns.md) | Finding a tested implementation pattern for a new command or mode |

For implementation workflow and registration, start with:

- [Implementing a New Command](../../guides/new_command_guide.md)
- [Implementing a New Mode](../../guides/new_mode_guide.md)

For translated user-facing descriptions, read [translation_guide.md](../../guides/translation_guide.md).
