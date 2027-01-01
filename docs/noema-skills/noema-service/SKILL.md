---
name: noema-service
description: List, control, tail logs, bind, or remove managed services.
---

# noema service

Alias: `svc`. Manage configured backend services via the local REST control handlers.

## Subcommands

- `list` (`ls`) -- List configured services, running state, role, peer, and binding.
- `start <id>` -- Start a managed service.
- `stop <id>` -- Stop a managed service.
- `restart <id>` -- Restart a managed service.
- `logs <id>` -- Tail logs; accepts `--lines <n>` (`-n`, default `80`) and `--follow` (`-f`).
- `bind <id>` (level: more) -- Bind service to `native`, `channel`, or `none`:
  - `--mode <native|channel|none>` -- Binding mode.
  - `--target <agent_id>` -- Target agent id.
  - `--port <port>` -- Reverse WS port (default `8301`).
  - `--restart` -- Restart service after saving binding.
- `remove <id>` (`rm`, level: expert) -- Remove service entry from config.

## Examples

```
noema service list
noema service restart qq_deepsuki
noema service logs qq_deepsuki --lines 120
noema service logs qq_deepsuki --follow
noema service bind qq_deepsuki --mode native --target miyu_im --port 8301 --restart
```

## Notes

- `remove` mutates the config file; confirm before deleting a user's service entry.

## Related

- `noema doctor` -- Diagnose backend availability.
- `noema config` -- Inspect or validate the underlying config JSON.
