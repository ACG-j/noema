---
name: noema-serve
description: Start the web console HTTP/WS server and message dispatcher runtime.
---

# noema serve

Alias: `start`. Runs the control-plane API, static web console, and enabled IM channel loops until SIGINT/SIGTERM.

## Arguments

- `[config]` -- Optional config JSON file path (same role as `--config`).

## Options

- `--port <port>` (`-p`) -- Override HTTP listen port.
- `--host <host>` -- Override HTTP listen host (level: more).
- `--require-mention` -- Require @mention before responding in group chats (level: more).
- `--workers <n>` (`-w`) -- Dispatcher worker thread count (default `2`, minimum `1`, level: expert).
- `--config <file>` (`-c`) -- Explicit config JSON file.

## Examples

```
noema serve
noema serve --port 8787
noema serve -c config/noema.example.json
```

## Notes

- If no config file exists, `serve` falls back to built-in defaults (`127.0.0.1:8787`) and auto-detects `web_dist_dir`.
- See `noema --agent-skill-doc configuration` for discovery order.

## Related

- `noema init` -- Create a persistent config file first.
- `noema open` -- Open the running web console in the browser.
- `noema status` -- Print a non-blocking status snapshot.
- `noema service` -- Manage external IM or agent backends.
