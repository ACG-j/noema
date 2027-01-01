#!/usr/bin/env python3
"""Cross-platform first-install and runtime verification for Noema."""

from __future__ import annotations

import argparse
import json
import os
import platform
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def run_cmd(
    cmd: list[str],
    env: dict[str, str],
    cwd: Path,
    timeout: int = 30,
) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        cmd,
        env=env,
        cwd=str(cwd),
        text=True,
        encoding="utf-8",
        errors="replace",
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=timeout,
    )


def assert_no_enosys(label: str, proc: subprocess.CompletedProcess[str]) -> None:
    combined = (proc.stdout or "") + "\n" + (proc.stderr or "")
    if "Function not implemented" in combined or "system:38" in combined:
        raise AssertionError(f"{label} hit OpenKAL ENOSYS [system:38]:\n{combined}")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", default="", help="Path to native noema binary")
    parser.add_argument("--okrun", default="", help="Path to okrun executable")
    parser.add_argument("--okb", default="", help="Path to noema-*.okb or noema.oke")
    parser.add_argument("--web-dist", default="apps/web/dist", help="Path to built web dist")
    parser.add_argument("--expect-version", default="", help="Expected substring in `version` output")
    parser.add_argument("--run-api-e2e", action="store_true", help="Also run tests/e2e/e2e_api.py")
    args = parser.parse_args()

    if not args.binary and not (args.okrun and args.okb):
        parser.error("provide either --binary or both --okrun and --okb")

    repo_root = Path(__file__).resolve().parent.parent
    example_cfg = repo_root / "config" / "noema.example.json"
    web_dist = Path(args.web_dist).resolve()
    cmd_prefix = (
        [str(Path(args.okrun).resolve()), str(Path(args.okb).resolve())]
        if args.okrun
        else [str(Path(args.binary).resolve())]
    )

    print(
        f"[verify] platform={platform.system()} arch={platform.machine()} "
        f"cmd={' '.join(cmd_prefix)}"
    )

    tmp_root = Path(tempfile.mkdtemp(prefix="noema-first-install-"))
    try:
        fake_home = tmp_root / "home"
        fake_home.mkdir()
        env = os.environ.copy()
        env["HOME"] = str(fake_home)
        env["USERPROFILE"] = str(fake_home)
        env["XDG_CONFIG_HOME"] = str(tmp_root / "xdg-config")
        env["XDG_STATE_HOME"] = str(tmp_root / "xdg-state")
        env["XLINGS_HOME"] = str(tmp_root / "xlings")

        # 1. version
        p = run_cmd([*cmd_prefix, "version"], env, repo_root)
        if p.returncode != 0:
            raise AssertionError(f"version failed ({p.returncode}): {p.stdout}\n{p.stderr}")
        if "noema" not in p.stdout.lower():
            raise AssertionError(f"unexpected version output: {p.stdout!r}")
        if args.expect_version and args.expect_version not in p.stdout:
            raise AssertionError(
                f"expected version {args.expect_version!r} in {p.stdout!r}"
            )
        print(f"  ok   version: {p.stdout.strip()}")

        # 2. --agent-skill-doc
        p = run_cmd([*cmd_prefix, "--agent-skill-doc"], env, repo_root)
        if p.returncode != 0 or not p.stdout.strip():
            raise AssertionError(
                f"--agent-skill-doc failed ({p.returncode}): {p.stdout}\n{p.stderr}"
            )
        print(f"  ok   --agent-skill-doc ({len(p.stdout)} bytes)")

        # 3. status on example config
        p = run_cmd([*cmd_prefix, "status", "-c", str(example_cfg)], env, repo_root)
        if p.returncode != 0:
            raise AssertionError(f"status failed ({p.returncode}): {p.stdout}\n{p.stderr}")
        status_json = json.loads(p.stdout)
        if status_json.get("service") != "noema":
            raise AssertionError(f"unexpected status payload: {status_json}")
        print(f"  ok   status (service=noema, version={status_json.get('version')})")

        # 4. init fresh config in isolated dir
        init_cfg = tmp_root / "fresh" / "config.json"
        p = run_cmd([*cmd_prefix, "init", "-c", str(init_cfg)], env, tmp_root)
        assert_no_enosys("init", p)
        if p.returncode != 0 or not init_cfg.is_file():
            raise AssertionError(f"init failed ({p.returncode}): {p.stdout}\n{p.stderr}")
        json.loads(init_cfg.read_text(encoding="utf-8"))
        print(f"  ok   init ({init_cfg})")

        # 5. doctor (must not hit OpenKAL ENOSYS [system:38])
        p = run_cmd([*cmd_prefix, "doctor", "-c", str(init_cfg)], env, tmp_root)
        assert_no_enosys("doctor", p)
        print(f"  ok   doctor (exit={p.returncode})")

        # 6. subos-check (may exit non-zero when xlings is absent, must not crash/ENOSYS)
        p = run_cmd([*cmd_prefix, "subos-check"], env, tmp_root)
        assert_no_enosys("subos-check", p)
        print(f"  ok   subos-check (exit={p.returncode})")

        # 7. Full API/WS/proxy/logs/diagnostics E2E
        if args.run_api_e2e:
            e2e_cmd = [sys.executable, str(repo_root / "tests" / "e2e" / "e2e_api.py")]
            if args.okrun:
                e2e_cmd += ["--okrun", str(Path(args.okrun).resolve()), "--okb", str(Path(args.okb).resolve())]
            else:
                e2e_cmd += ["--binary", str(Path(args.binary).resolve())]
            e2e_cmd += ["--web-dist", str(web_dist)]
            ep = run_cmd(e2e_cmd, os.environ.copy(), repo_root, timeout=120)
            if ep.returncode != 0:
                raise AssertionError(
                    f"e2e_api.py failed ({ep.returncode}):\n{ep.stdout}\n{ep.stderr}"
                )
            print(f"  ok   e2e_api.py: {ep.stdout.strip()}")

        print("[verify] ALL PASSED")
        return 0
    finally:
        shutil.rmtree(tmp_root, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
