---
name: noema-configuration
description: Config discovery order, platform directories, and default JSON values.
---

# noema configuration

Reference topic for how Noema resolves config, state, and `web_dist_dir` paths across platforms via `mcpplibs.os`.

## Config Discovery Order

When `-c` / `--config` is not passed:

1. `./config/noema.json`
2. Platform config dir: `<config_dir>/noema/config.json`
   - Linux: `$XDG_CONFIG_HOME/noema/config.json` (fallback `~/.config/noema/config.json`)
   - macOS: `~/Library/Application Support/noema/config.json`
   - Windows: `%APPDATA%/noema/config.json`
3. `./config/noema.example.json`
4. Built-in defaults (`serve`, `status`, `doctor`, and `service list` only)

## Built-in Defaults

- `listen_host`: `127.0.0.1`
- `listen_port`: `8787`
- `personas_dir`: `<config_dir>/noema/personas`
- `sessions_file`: `<state_dir>/noema/sessions.json`

## `web_dist_dir` Detection Order

1. `./apps/web/dist`
2. `./web/dist`
3. Executable image directory (`web/dist`, `../web/dist`, `../apps/web/dist`)
4. `$XLINGS_HOME/data/xpkgs/acg-j-x-noema/*/web/dist` (or `~/.xlings/...`)

## Related Commands

- `noema init` -- Write defaults to disk.
- `noema config path` -- Print the resolved path.
- `noema config validate` -- Validate an existing file.
