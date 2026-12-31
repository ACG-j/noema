---
name: noema-status
description: Show status snapshot as JSON or compact text summary.
---

# noema status

Read the resolved config (or defaults if none exists) and print version, listen address, channel/agent/service counts.

## Arguments

- `[config]` -- Optional config JSON file path.

## Options

- `--format <json|text>` -- Output format (`json` default for scripts, `text` for humans).
- `--config <file>` (`-c`) -- Explicit config JSON file.

## Examples

```
noema status
noema status --format text
```

## Related

- `noema serve` -- Start the server described by status.
- `noema doctor` -- Probe host binaries and backend readiness.
