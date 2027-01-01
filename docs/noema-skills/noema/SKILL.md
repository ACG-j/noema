---
name: noema
description: Overview of noema CLI workflows, global options, and agent skill topics.
---

# noema

Bridge between multi-IM channels (starting with OneBot v11 / QQ) and multi-AI agents, managed with xlings SubOS.

## Workflow

1. Check host prerequisites: `noema doctor`
2. Create user config if missing: `noema init`
3. Start the web console and runtime: `noema serve`
4. Open the console in your browser: `noema open`
5. Inspect or restart managed backends: `noema service list`
6. Check or update components: `noema update --check`

## Global Options

- `--config <file>` (`-c`) -- Explicit config JSON path; overrides auto-discovery.

## Examples

```
noema doctor
noema init
noema serve
noema --agent-skill-doc configuration
```

## Notes

- Default `--help` shows common commands only; pass `--help --all` for `more` and `--help --all --expert` for `expert`.
- Config format, discovery order, and defaults are documented in `noema --agent-skill-doc configuration`.
