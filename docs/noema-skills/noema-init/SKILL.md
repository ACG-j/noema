---
name: noema-init
description: Create a default user config file with auto-detected web_dist_dir.
---

# noema init

Write a default user configuration JSON file using platform config and state directories.

## Options

- `--force` -- Overwrite an existing config file. Without it, an existing file is left untouched and exit code is 0.
- `--port <port>` (`-p`) -- Set default HTTP listen port (default `8787`, level: more).
- `--host <host>` -- Set default HTTP listen host (default `127.0.0.1`, level: expert).
- `--config <file>` (`-c`) -- Target config path instead of the platform default.

## Examples

```
noema init
noema init --force --port 9090
```

## Related

- `noema serve` -- Start the runtime with the generated config.
- `noema doctor` -- Verify host tools and managed backends.
