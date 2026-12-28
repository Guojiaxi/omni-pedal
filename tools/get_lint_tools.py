#!/usr/bin/env python3
"""Downloads clang-tidy and clang-format into .tools/, for `make lint`.

Needs no pip or admin rights. Each package comes from PyPI at a fixed version
and must match the checksum below. Runs on 64-bit x86 Linux, including WSL.
"""
import hashlib
import io
import json
import pathlib
import sys
import urllib.request
import zipfile

VERSION = "23.1.8"
PACKAGES = {
    "clang-tidy": "d16f6fce21253a8794c0a4b9ac60eb79b60ede5c4386d5b5f853c9fb2ebab61f",
    "clang-format": "c19d177badee30701cdfc7d943102a806bf8455bd5061efda2082f68752ef843",
}
TOOLS = pathlib.Path(__file__).resolve().parent.parent / ".tools"


def fetch(name, sha256):
    with urllib.request.urlopen(f"https://pypi.org/pypi/{name}/{VERSION}/json", timeout=30) as reply:
        files = json.load(reply)["urls"]
    urls = [f["url"] for f in files if f["digests"]["sha256"] == sha256]
    if not urls:
        sys.exit(f"{name} {VERSION}: PyPI has no file with the expected checksum")
    with urllib.request.urlopen(urls[0], timeout=120) as reply:
        data = reply.read()
    if hashlib.sha256(data).hexdigest() != sha256:
        sys.exit(f"{name} {VERSION}: the download does not match its checksum")
    return data


def main():
    stamp = TOOLS / "version"
    if stamp.exists() and stamp.read_text() == VERSION:
        return
    for name, sha256 in PACKAGES.items():
        print(f"downloading {name} {VERSION}")
        with zipfile.ZipFile(io.BytesIO(fetch(name, sha256))) as package:
            package.extractall(TOOLS)
        (TOOLS / name.replace("-", "_") / "data/bin" / name).chmod(0o755)
    stamp.write_text(VERSION)


if __name__ == "__main__":
    main()
