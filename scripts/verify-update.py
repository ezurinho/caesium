#!/usr/bin/env python3
"""Verify Caesium's update contract against a release feed (GitHub by default).

Checks: valid semver tag, newer-vs-installed comparison, caesium.exe and
SHA256SUMS.txt assets present, downloaded caesium.exe hashes to the published
SHA-256, and the version matches --expected-version when given. Uses only the
standard library so it runs on any machine with Python 3.10+.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
import tempfile
import urllib.request
from pathlib import Path

API = "https://api.github.com/repos/ezurinho/caesium/releases/latest"
SEMVER = re.compile(r"^[vV]?(\d+)\.(\d+)\.(\d+)$")


def parse_version(text: str) -> tuple[int, int, int] | None:
    match = SEMVER.match(text.strip())
    if not match:
        return None
    return tuple(int(part) for part in match.groups())  # type: ignore[return-value]


def fetch(url: str, max_bytes: int) -> bytes:
    request = urllib.request.Request(
        url,
        headers={
            "Accept": "application/vnd.github+json",
            "X-GitHub-Api-Version": "2022-11-28",
            "User-Agent": "Caesium-verify-update",
        },
    )
    with urllib.request.urlopen(request, timeout=60) as response:
        data = response.read(max_bytes + 1)
    if len(data) > max_bytes:
        raise ValueError(f"{url} exceeds {max_bytes} bytes")
    return data


def checksum_for(sums_text: str, asset_name: str) -> str:
    for raw in sums_text.splitlines():
        line = raw.strip()
        if len(line) < 67:
            continue
        digest = line[:64]
        if not re.fullmatch(r"[0-9a-fA-F]{64}", digest):
            continue
        if line[64] == " " and line[65] in " *" and line[66:] == asset_name:
            return digest.lower()
    return ""


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--api-url", default=API)
    parser.add_argument("--installed", required=True)
    parser.add_argument("--expected-version", default="")
    args = parser.parse_args()

    installed = parse_version(args.installed)
    if not installed:
        print(f"FAIL installed version is not semver: {args.installed}", file=sys.stderr)
        return 1

    feed = json.loads(fetch(args.api_url, 2 * 1024 * 1024))
    tag = str(feed.get("tag_name", ""))
    published = parse_version(tag)
    if not published:
        print(f"FAIL release tag is not semver: {tag!r}", file=sys.stderr)
        return 1
    version = ".".join(str(part) for part in published)
    if args.expected_version and version != args.expected_version:
        print(f"FAIL expected {args.expected_version}, feed says {version}", file=sys.stderr)
        return 1

    assets = {asset.get("name"): asset.get("browser_download_url") for asset in feed.get("assets", [])}
    exe_url = assets.get("caesium.exe")
    sums_url = assets.get("SHA256SUMS.txt")
    if not exe_url or not sums_url:
        print(f"FAIL missing assets; feed has {sorted(name for name in assets if name)}", file=sys.stderr)
        return 1

    sums_text = fetch(sums_url, 256 * 1024).decode("utf-8", errors="replace")
    expected = checksum_for(sums_text, "caesium.exe")
    if not expected:
        print("FAIL SHA256SUMS.txt has no caesium.exe entry", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix="caesium-update-") as temp:
        target = Path(temp) / "caesium.exe"
        target.write_bytes(fetch(exe_url, 32 * 1024 * 1024))
        actual = hashlib.sha256(target.read_bytes()).hexdigest()
    if actual != expected:
        print(f"FAIL checksum mismatch: published {expected}, downloaded {actual}", file=sys.stderr)
        return 1

    newer = published > installed
    state = "update available" if newer else "up to date"
    print(f"ok feed version {version} (installed {args.installed}) · {state}")
    print(f"ok assets caesium.exe + SHA256SUMS.txt · sha256 {actual}")
    print(f"ok notes {len(str(feed.get('body', '')))} chars · {feed.get('html_url', '')}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
