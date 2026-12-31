---
name: noema-config
description: Print resolved config path, dump parsed JSON, or validate config file.
---

# noema config

Level: `more`. Inspect or validate the active Noema configuration JSON.

## Subcommands

- `path` -- Print the resolved config path (or default path with `(not created)`).
- `show` -- Print the parsed and normalized config JSON. Fails if no config file exists.
- `validate` -- Parse and validate the config JSON file; exits 0 with `ok: <path>` or 1 on error.

## Options

- `--config <file>` (`-c`) -- Explicit config JSON path.

## Examples

```
noema config path
noema config validate
noema config show
```

## Notes

- See `noema --agent-skill-doc configuration` for discovery order and defaults.

## Related

- `noema init` -- Generate a new default config file.
- `noema serve` -- Start the runtime using this config.
