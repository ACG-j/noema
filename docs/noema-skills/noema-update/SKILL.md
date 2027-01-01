---
name: noema-update
description: Check or update noema, miyu, and deepsuki versions.
---

# noema update

Inspect installed and latest versions of `noema`, `miyu`, and `deepsuki`, and optionally run an update with automatic service restart.

## Arguments

- `[id]` -- Optional component id (`noema`, `miyu`, or `deepsuki`).

## Options

- `--check` -- Check versions without updating.
- `--plugins` -- Update Miyu plugins only.
- `--no-restart` -- Skip automatic restart of affected services after update.
- `--json` -- Print raw JSON response.

## Examples

```
noema update --check
noema update deepsuki
noema update miyu --plugins --no-restart
```

## Related

- `noema version` -- Print local noema binary version.
- `noema doctor` -- Check host prerequisites and integrations.
- `noema service` -- Restart or inspect managed services.
