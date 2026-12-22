#!/usr/bin/env python3
"""Verify Caesium's update contract against a release feed (GitHub by default).

Checks: valid semver tag, newer-vs-installed comparison, the required
caesium.exe and caesium-core.dll assets, the optional caesium-sandbox.exe and
caesium-signatures.json assets when the release lists them, SHA256SUMS.txt
lines for every file, the GitHub asset digest when the feed has one, and the
downloaded SHA-256 of every file. Run with --self-test for an offline check
against a local HTTP server with fake files.
"""

from __future__ import annotations

import argparse
import hashlib
import http.server
import json
import re
import sys
import tempfile
import threading
import urllib.request
from pathlib import Path

API = "https://api.github.com/repos/ezurinho/caesium/releases/latest"
SEMVER = re.compile(r"^[vV]?(\d+)\.(\d+)\.(\d+)$")
REQUIRED = ("caesium.exe", "caesium-core.dll")
OPTIONAL = ("caesium-sandbox.exe", "caesium-signatures.json")


class VerifyError(Exception):
    pass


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
        raise VerifyError(f"{url} exceeds {max_bytes} bytes")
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


def verify_feed(feed: dict, installed_text: str, fetch_bytes, expected_version: str = "") -> dict:
    installed = parse_version(installed_text)
    if not installed:
        raise VerifyError(f"installed version is not semver: {installed_text}")
    tag = str(feed.get("tag_name", ""))
    published = parse_version(tag)
    if not published:
        raise VerifyError(f"release tag is not semver: {tag!r}")
    version = ".".join(str(part) for part in published)
    if expected_version and version != expected_version:
        raise VerifyError(f"expected {expected_version}, feed says {version}")

    assets = {}
    for asset in feed.get("assets", []):
        name = asset.get("name")
        if name:
            assets[name] = asset
    sums_asset = assets.get("SHA256SUMS.txt")
    if not sums_asset or not sums_asset.get("browser_download_url"):
        raise VerifyError("missing SHA256SUMS.txt asset")
    sums_text = fetch_bytes(sums_asset["browser_download_url"], 256 * 1024).decode(
        "utf-8", errors="replace"
    )

    files = []
    for name in REQUIRED + OPTIONAL:
        asset = assets.get(name)
        url = str(asset.get("browser_download_url", "")) if asset else ""
        expected = checksum_for(sums_text, name)
        required = name in REQUIRED
        if not url and not expected:
            if required:
                raise VerifyError(f"missing required asset: {name}")
            continue
        if not url:
            raise VerifyError(f"missing asset: {name}")
        if not expected:
            raise VerifyError(f"SHA256SUMS.txt has no line for {name}")
        digest = str(asset.get("digest", "")).lower()
        if digest.startswith("sha256:"):
            hex_digest = digest[len("sha256:") :]
            if re.fullmatch(r"[0-9a-f]{64}", hex_digest) and hex_digest != expected:
                raise VerifyError(f"SHA256SUMS.txt does not match the GitHub digest for {name}")
        data = fetch_bytes(url, 32 * 1024 * 1024)
        actual = hashlib.sha256(data).hexdigest()
        if actual != expected:
            raise VerifyError(
                f"checksum mismatch for {name}: published {expected}, downloaded {actual}"
            )
        files.append({"name": name, "sha256": actual, "size": len(data)})

    return {
        "version": version,
        "installed": installed_text,
        "newer": published > installed,
        "files": files,
    }


def self_test() -> int:
    with tempfile.TemporaryDirectory(prefix="caesium-verify-") as temp:
        root = Path(temp)
        payloads = {
            "caesium.exe": b"MZ fake caesium exe\n" * 64,
            "caesium-core.dll": b"MZ fake caesium core\n" * 64,
            "caesium-sandbox.exe": b"MZ fake caesium sandbox\n" * 32,
            "caesium-signatures.json": b'{"symbols": []}\n',
        }
        for name, data in payloads.items():
            (root / name).write_bytes(data)
        digests = {}
        sums_lines = []
        for name, data in payloads.items():
            digest = hashlib.sha256(data).hexdigest()
            digests[name] = digest
            sums_lines.append(f"{digest}  {name}")
        (root / "SHA256SUMS.txt").write_text("\n".join(sums_lines) + "\n", encoding="ascii")

        class Quiet(http.server.SimpleHTTPRequestHandler):
            def log_message(self, format, *args):
                pass

        def handler(*args, **kwargs):
            return Quiet(*args, directory=str(root), **kwargs)

        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        base = f"http://127.0.0.1:{server.server_address[1]}"
        cases = 0
        try:
            def make_feed(tag="v9.9.9", names=tuple(payloads), digest_override=None, sums=True):
                assets = []
                for name in names:
                    asset = {"name": name, "browser_download_url": f"{base}/{name}"}
                    digest = digests.get(name, "")
                    if digest_override and name in digest_override:
                        digest = digest_override[name]
                    if digest:
                        asset["digest"] = "sha256:" + digest
                    assets.append(asset)
                if sums:
                    assets.append(
                        {"name": "SHA256SUMS.txt", "browser_download_url": f"{base}/SHA256SUMS.txt"}
                    )
                return {
                    "tag_name": tag,
                    "html_url": f"https://example.test/{tag}",
                    "body": "notes",
                    "assets": assets,
                }

            def local_fetch(url, max_bytes):
                with urllib.request.urlopen(url, timeout=10) as response:
                    data = response.read(max_bytes + 1)
                if len(data) > max_bytes:
                    raise VerifyError(f"{url} exceeds {max_bytes} bytes")
                return data

            def expect_fail(label, feed, installed="0.1.0", expected_version=""):
                nonlocal cases
                cases += 1
                try:
                    verify_feed(feed, installed, local_fetch, expected_version)
                except VerifyError:
                    return
                raise AssertionError(f"self-test case should fail: {label}")

            good = verify_feed(make_feed(), "0.1.0", local_fetch, "9.9.9")
            assert good["newer"] and len(good["files"]) == 4, good
            cases += 1
            current = verify_feed(make_feed(), "9.9.9", local_fetch)
            assert not current["newer"], current
            cases += 1

            original_sums = (root / "SHA256SUMS.txt").read_text(encoding="ascii")
            minimal_sums = (
                "\n".join(
                    line
                    for line in original_sums.splitlines()
                    if "caesium-sandbox.exe" not in line
                    and "caesium-signatures.json" not in line
                )
                + "\n"
            )
            (root / "SHA256SUMS.txt").write_text(minimal_sums, encoding="ascii")
            minimal = verify_feed(
                make_feed(names=("caesium.exe", "caesium-core.dll")), "0.1.0", local_fetch
            )
            assert [item["name"] for item in minimal["files"]] == ["caesium.exe", "caesium-core.dll"]
            cases += 1
            (root / "SHA256SUMS.txt").write_text(original_sums, encoding="ascii")

            expect_fail("missing core", make_feed(names=("caesium.exe",)))
            expect_fail("missing sums", make_feed(sums=False))
            expect_fail("digest mismatch", make_feed(digest_override={"caesium.exe": "0" * 64}))
            expect_fail("wrong expected version", make_feed(), expected_version="1.0.0")
            expect_fail(
                "sums line without asset",
                make_feed(names=("caesium.exe", "caesium-core.dll", "caesium-signatures.json")),
            )

            original_core = (root / "caesium-core.dll").read_bytes()
            (root / "caesium-core.dll").write_bytes(original_core + b"tamper")
            expect_fail("checksum mismatch", make_feed())
            (root / "caesium-core.dll").write_bytes(original_core)

            trimmed = [
                line for line in original_sums.splitlines() if "caesium-sandbox.exe" not in line
            ]
            (root / "SHA256SUMS.txt").write_text("\n".join(trimmed) + "\n", encoding="ascii")
            expect_fail("optional asset without checksum", make_feed())
            (root / "SHA256SUMS.txt").write_text(original_sums, encoding="ascii")
        finally:
            server.shutdown()
            server.server_close()
    print(f"ok self-test: {cases} cases passed offline")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--api-url", default=API)
    parser.add_argument("--installed", default="")
    parser.add_argument("--expected-version", default="")
    parser.add_argument("--self-test", action="store_true", help="run the offline self test and exit")
    args = parser.parse_args()
    if args.self_test:
        try:
            return self_test()
        except (AssertionError, VerifyError, OSError) as error:
            print(f"FAIL self-test: {error}", file=sys.stderr)
            return 1
    if not args.installed:
        parser.error("--installed is required unless --self-test is used")
    try:
        feed = json.loads(fetch(args.api_url, 2 * 1024 * 1024))
        result = verify_feed(feed, args.installed, fetch, args.expected_version)
    except (VerifyError, ValueError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        return 1
    state = "update available" if result["newer"] else "up to date"
    print(f"ok feed version {result['version']} (installed {result['installed']}) · {state}")
    for item in result["files"]:
        print(f"ok {item['name']} · sha256 {item['sha256']} · {item['size']} bytes")
    print(f"ok notes {len(str(feed.get('body', '')))} chars · {feed.get('html_url', '')}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
