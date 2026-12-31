#!/usr/bin/env python3
"""Set Noema version across all canonical source files from a release tag."""

from __future__ import annotations

import json
import pathlib
import re
import sys

SEMVER_RE = re.compile(r"^v?(\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?)$")
ROOT = pathlib.Path(__file__).resolve().parent.parent


def replace_once(path: pathlib.Path, pattern: str, replacement: str) -> None:
    text = path.read_text(encoding="utf-8")
    new_text, count = re.subn(pattern, replacement, text, count=1, flags=re.MULTILINE)
    if count != 1:
        sys.exit(f"error: expected 1 match for {pattern!r} in {path}, got {count}")
    path.write_text(new_text, encoding="utf-8")


def main() -> int:
    if len(sys.argv) != 2:
        sys.exit("usage: set_version.py <X.Y.Z[-prerelease] | vX.Y.Z[-prerelease]>")
    match = SEMVER_RE.match(sys.argv[1].strip())
    if not match:
        sys.exit(f"error: invalid version '{sys.argv[1]}' (expected X.Y.Z[-prerelease])")
    version = match.group(1)

    replace_once(
        ROOT / "mcpp.toml",
        r'^version\s*=\s*"[^"]+"',
        f'version = "{version}"',
    )
    replace_once(
        ROOT / "core/src/model.cppm",
        r'^inline constexpr std::string_view kVersion\s*=\s*"[^"]+";',
        f'inline constexpr std::string_view kVersion = "{version}";',
    )
    pkg_json = ROOT / "apps/web/package.json"
    data = json.loads(pkg_json.read_text(encoding="utf-8"))
    data["version"] = version
    pkg_json.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    print(f"version set to {version}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
