#!/usr/bin/env python3
"""Generate deterministic Git build identity metadata (build-info.json) for app bundles."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from runtime_script_patch import atomic_write

ROOT = Path(__file__).resolve().parents[1]
HEX40 = re.compile(r"^[0-9a-f]{40}$")
FILENAME = "build-info.json"


def _git(repo: Path, args: list[str], env: dict[str, str] | None = None) -> str:
    try:
        res = subprocess.run(
            ["git", "-C", str(repo), *args],
            capture_output=True,
            text=True,
            env=env,
            check=False,
        )
    except OSError:
        return ""
    return res.stdout.strip() if res.returncode == 0 else ""


def compute_working_tree_sha(repo: Path, fallback_commit: str = "") -> str:
    git_dir_raw = _git(repo, ["rev-parse", "--git-dir"])
    if git_dir_raw:
        git_dir = Path(git_dir_raw)
        if not git_dir.is_absolute():
            git_dir = (repo / git_dir).resolve()
        try:
            with tempfile.TemporaryDirectory() as td:
                tmp_idx = Path(td) / "index"
                src_idx = git_dir / "index"
                if src_idx.is_file():
                    shutil.copy2(src_idx, tmp_idx)
                env = {**os.environ, "GIT_INDEX_FILE": str(tmp_idx)}
                add_res = subprocess.run(
                    ["git", "-C", str(repo), "add", "-A"],
                    env=env,
                    capture_output=True,
                    text=True,
                    check=False,
                )
                if add_res.returncode == 0:
                    tree = _git(repo, ["write-tree"], env=env).lower()
                    if HEX40.match(tree):
                        return tree
        except OSError:
            pass
    if fallback_commit:
        head_tree = _git(repo, ["rev-parse", f"{fallback_commit}^{{tree}}"]).lower()
        if HEX40.match(head_tree):
            return head_tree
    return ""


def collect_build_info(repo: Path = ROOT) -> dict:
    commit = _git(repo, ["rev-parse", "HEAD"]).lower()
    if not HEX40.match(commit):
        commit = ""

    base = ""
    if commit:
        for ref in ("refs/remotes/origin/main", "origin/main"):
            cand = _git(repo, ["merge-base", commit, ref]).lower()
            if HEX40.match(cand):
                base = cand
                break

    tree = compute_working_tree_sha(repo, fallback_commit=commit)

    # Lets the updater refuse a signed release older than the installed build.
    commit_time = _git(repo, ["show", "-s", "--format=%ct", commit]) if commit else ""

    ancestors: list[str] = []
    if commit:
        rev_out = _git(repo, ["rev-list", "--max-count=64", commit])
        for line in rev_out.splitlines():
            sha = line.strip().lower()
            if HEX40.match(sha):
                ancestors.append(sha)

    return {
        "version": 1,
        "git_commit": commit,
        "git_base": base,
        "git_tree": tree,
        "commit_time": int(commit_time) if commit_time.isdigit() else 0,
        "ancestors": ancestors,
    }


def build_info_bytes(repo: Path = ROOT) -> bytes:
    record = collect_build_info(repo)
    return (json.dumps(record, indent=2, sort_keys=True) + "\n").encode("utf-8")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", type=Path, default=ROOT)
    parser.add_argument("-o", "--output", type=Path, default=None)
    parser.add_argument("--field", choices=("git_commit", "git_base", "git_tree"), default=None)
    args = parser.parse_args()
    repo = args.repo.resolve()
    if args.field:
        info = collect_build_info(repo)
        print(info.get(args.field, ""))
        return
    payload = build_info_bytes(repo)
    if args.output is not None:
        atomic_write(args.output, payload)
    else:
        print(payload.decode("utf-8"), end="")


if __name__ == "__main__":
    main()
