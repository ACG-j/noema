---
name: noema-subos
description: List xlings SubOS sandboxes, running sessions, logs, or stop a session.
---

# noema subos

Level: `expert`. Low-level wrappers over `/api/v1/subos*` endpoints for diagnosing xlings SubOS environments.

## Subcommands

- `list` (`ls`) -- List xlings SubOS environments.
- `ps [name]` -- List running SubOS sessions (optionally filtered by name).
- `logs <name>` -- Tail exec logs for a SubOS; accepts `--lines <n>` (`-n`, default `80`).
- `stop <name>` -- Stop a running SubOS session.

## Examples

```
noema subos list
noema subos ps
noema subos logs noema-agent --lines 80
```

## Notes

- Prefer `noema service` for day-to-day backend control; use `subos` only for sandbox troubleshooting.

## Related

- `noema subos-check` -- Verify xlings availability and free port probing.
- `noema service` -- High-level managed service control.
