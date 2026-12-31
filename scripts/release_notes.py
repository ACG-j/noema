#!/usr/bin/env python3
"""Generate categorized Markdown release notes from Conventional Commits."""

from __future__ import annotations

import argparse
import re
import subprocess
import sys

CONV_RE = re.compile(r"^([a-zA-Z]+)(?:\(([^)]+)\))?(!)?:\s*(.+)$")
REPO_URL = "https://github.com/ACG-j/noema"

SECTIONS = [
    ("feat", "新功能"),
    ("fix", "问题修复"),
    ("perf", "性能与重构"),
    ("refactor", "性能与重构"),
    ("docs", "文档与构建"),
    ("build", "文档与构建"),
    ("ci", "文档与构建"),
    ("other", "其他变更"),
]
SECTION_ORDER = ["新功能", "问题修复", "性能与重构", "文档与构建", "其他变更"]


def git(*args: str) -> str:
    res = subprocess.run(["git", *args], check=True, text=True, capture_output=True)
    return res.stdout


def list_tags() -> list[str]:
    out = git("tag", "--list", "v*", "--sort=-creatordate")
    return [line.strip() for line in out.splitlines() if line.strip()]


def find_prev_tag(tag: str) -> str | None:
    try:
        prev = git("describe", "--tags", "--abbrev=0", "--match", "v*", f"{tag}^").strip()
        return prev or None
    except subprocess.CalledProcessError:
        return None


def collect_commits(rev_range: str) -> list[tuple[str, str]]:
    out = git("log", "--no-merges", "--format=%h%x09%s", rev_range)
    items: list[tuple[str, str]] = []
    for line in out.splitlines():
        if "\t" not in line:
            continue
        sha, subject = line.split("\t", 1)
        items.append((sha.strip(), subject.strip()))
    return items


def render_notes(tag: str, prev_tag: str | None, include_assets: bool) -> str:
    version = tag[1:] if tag.startswith("v") else tag
    rev_range = f"{prev_tag}..{tag}" if prev_tag else tag
    commits = collect_commits(rev_range)

    type_to_section = dict(SECTIONS)
    grouped: dict[str, list[str]] = {name: [] for name in SECTION_ORDER}
    breaking: list[str] = []

    for sha, subject in commits:
        m = CONV_RE.match(subject)
        if m:
            ctype, scope, bang, desc = m.group(1).lower(), m.group(2), m.group(3), m.group(4).strip()
            if ctype in ("chore", "release", "style") and not bang:
                continue
            prefix = f"**{scope}**: " if scope else ""
            bullet = f"- {prefix}{desc} (`{sha}`)"
            if bang:
                breaking.append(bullet)
            section = type_to_section.get(ctype, "其他变更")
            grouped[section].append(bullet)
        else:
            grouped["其他变更"].append(f"- {subject} (`{sha}`)")

    label = "pre-release" if "-" in version else "release"
    lines: list[str] = [
        f"Noema {version} {label}（双架构 OpenKAL `.okb`：`x86_64` + `aarch64`，含预构建 Web 控制台）。",
        "",
    ]

    if breaking:
        lines.append("## 破坏性变更")
        lines.extend(breaking)
        lines.append("")

    has_any = False
    for section in SECTION_ORDER:
        entries = grouped[section]
        if not entries:
            continue
        has_any = True
        lines.append(f"## {section}")
        lines.extend(entries)
        lines.append("")

    if not has_any:
        lines.append("## 变更")
        lines.append("- 常规维护与构建更新")
        lines.append("")

    if include_assets:
        lines.extend([
            "## 产物说明",
            f"- `noema-openkal.tar.gz`：包含 `openkal/noema-{version}.okb`、`web/dist/`、`config/noema.example.json`、`LICENSE`",
            f"- `noema-{version}.okb`：双架构 OpenKAL bundle（Linux / macOS / Windows 经 `okrun` 或内置 `libokrun` 运行）",
            "- `SHA256SUMS.txt`：SHA-256 校验和",
            "",
        ])

    if prev_tag:
        lines.append(f"**完整对比**：{REPO_URL}/compare/{prev_tag}...{tag}")
    return "\n".join(lines).rstrip() + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate Noema release notes from git commits.")
    parser.add_argument("--tag", help="Target release tag (e.g. v0.0.1-rc3)")
    parser.add_argument("--prev-tag", help="Override previous tag for comparison")
    parser.add_argument("--output", help="Write Markdown to file instead of stdout")
    parser.add_argument("--no-assets", action="store_true", help="Omit asset description section")
    args = parser.parse_args()

    tag = args.tag
    if not tag:
        tags = list_tags()
        if not tags:
            sys.exit("error: no v* tags found; pass --tag explicitly")
        tag = tags[0]

    prev = args.prev_tag if args.prev_tag is not None else find_prev_tag(tag)
    if prev == "":
        prev = None

    md = render_notes(tag, prev, include_assets=not args.no_assets)
    if args.output:
        with open(args.output, "w", encoding="utf-8") as f:
            f.write(md)
    else:
        sys.stdout.write(md)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
