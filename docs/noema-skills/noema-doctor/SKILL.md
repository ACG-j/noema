---
name: noema-doctor
description: Check xlings, Miyu, DeepSuki, and local CLI agent readiness.
---

# noema doctor

Run the local setup probe (`GET /api/v1/setup/probe` in-process) and report whether the host is ready to run Noema.

## Options

- `--json` -- Print the raw probe JSON envelope for scripts and agents.
- `--config <file>` (`-c`) -- Explicit config JSON file.

## Examples

```
noema doctor
noema doctor --json
```

## Related

- `noema init` -- Create the default user config file.
- `noema service` -- Start, stop, or inspect managed services.
- `noema update` -- Check or update noema, miyu, and deepsuki.
