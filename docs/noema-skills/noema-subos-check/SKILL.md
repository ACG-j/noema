---
name: noema-subos-check
description: Check xlings availability and probe an available local TCP port.
---

# noema subos-check

Level: `more`. Verify that `xlings` is installed and callable, then probe the next free localhost TCP port.

## Options

- `--start-port <port>` -- Starting TCP port for the probe (default `3001`).

## Examples

```
noema subos-check
noema subos-check --start-port 4000
```

## Related

- `noema doctor` -- Run full environment diagnostics.
- `noema subos` -- Inspect or stop xlings SubOS sessions.
