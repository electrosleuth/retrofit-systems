#!/usr/bin/env python3

import json
from pathlib import Path
import subprocess
import sys


def load_release(repo_root: Path) -> str:
    versions_path = repo_root / "versions.json"
    with versions_path.open(encoding="utf-8") as versions_file:
        versions = json.load(versions_file)

    if not isinstance(versions, dict):
        raise ValueError(f"{versions_path} must contain a JSON object")
    release = versions.get("release")
    if not isinstance(release, str) or not release:
        raise ValueError(
            f"{versions_path} must contain a non-empty string 'release' field"
        )
    if Path(release).name != release:
        raise ValueError(f"Release must be a safe filename component: {release!r}")
    return release


def git(repo_root: Path, *args: str, capture_output: bool = False) -> str:
    result = subprocess.run(
        ["git", *args],
        cwd=repo_root,
        check=True,
        stdout=subprocess.PIPE if capture_output else None,
        text=True if capture_output else None,
    )
    return result.stdout if capture_output else ""


def tag_exists_locally(repo_root: Path, tag: str) -> bool:
    result = subprocess.run(
        ["git", "rev-parse", "--verify", "--quiet", f"refs/tags/{tag}"],
        cwd=repo_root,
        check=False,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    if result.returncode not in (0, 1):
        raise subprocess.CalledProcessError(result.returncode, result.args)
    return result.returncode == 0


def create_release_tag(repo_root: Path) -> str:
    tag = f"rs1_fw_{load_release(repo_root)}"

    subprocess.run(
        ["git", "check-ref-format", f"refs/tags/{tag}"],
        cwd=repo_root,
        check=True,
        stdout=subprocess.DEVNULL,
    )
    if tag_exists_locally(repo_root, tag):
        raise RuntimeError(f"Tag already exists locally: {tag}")

    remote_tags = git(
        repo_root,
        "ls-remote",
        "--tags",
        "origin",
        f"refs/tags/{tag}",
        capture_output=True,
    )
    if remote_tags.strip():
        raise RuntimeError(f"Tag already exists on origin: {tag}")

    git(repo_root, "tag", tag)
    try:
        git(repo_root, "push", "origin", f"refs/tags/{tag}")
    except subprocess.CalledProcessError:
        git(repo_root, "tag", "--delete", tag)
        raise
    return tag


if __name__ == "__main__":
    if len(sys.argv) != 1:
        print(f"Usage: {Path(__file__).name}", file=sys.stderr)
        raise SystemExit(2)

    repo_root = Path(__file__).resolve().parents[2]
    try:
        tag = create_release_tag(repo_root)
    except (FileNotFoundError, json.JSONDecodeError, KeyError, RuntimeError,
            ValueError, subprocess.CalledProcessError) as error:
        print(f"Could not create release tag: {error}", file=sys.stderr)
        raise SystemExit(1)
    print(f"Created and pushed release tag {tag}")
