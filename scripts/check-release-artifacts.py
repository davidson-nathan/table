#!/usr/bin/env python3
"""Verify existing release artifacts against the supplied Git tag. Read-only."""
import argparse
import email
import hashlib
import json
from pathlib import Path
import re
import tarfile
import zipfile

PACKAGES = {"cfx": "@nathansan/cfx", "termage": "@nathansan/termage",
            "table": "@nathansan/table", "tlps": "@nathansan/tlps"}
EXTENSIONS = {"cfx": "cfx", "tlps": "tlps"}
TARGETS = {"linux-x64", "linux-arm64", "darwin-x64", "darwin-arm64", "win32-x64"}
TAG = re.compile(r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(?:-[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*)?")

def version_from_tag(tag):
    if not TAG.fullmatch(tag):
        raise ValueError(f"Invalid release tag: {tag}")
    return tag[1:]

def python_version(version):
    # Release candidates used by the current wheel workflow.
    return re.sub(r"-(alpha|beta|rc)\.?([0-9]+)$",
                  lambda m: {"alpha": "a", "beta": "b", "rc": "rc"}[m[1]] + m[2],
                  version)

def zip_json(path, member):
    with zipfile.ZipFile(path) as archive:
        return json.loads(archive.read(member))

def npm_manifest(path):
    with tarfile.open(path, "r:gz") as archive:
        member = archive.extractfile("package/package.json")
        if member is None:
            raise ValueError(f"{path}: missing package metadata")
        return json.load(member)

def verify(project, tag, directory):
    version = version_from_tag(tag)
    files = [p for p in directory.rglob("*") if p.is_file()]
    if project == "tulipscript":
        for suffix in ("linux-amd64", "wasm"):
            path = directory / f"tulipscript-{tag}-{suffix}.tar.gz"
            if not path.is_file() or path.stat().st_size == 0:
                raise ValueError(f"Missing or empty {path.name}")
        for algorithm in ("sha256", "sha512"):
            sums = directory / f"{algorithm.upper()}-SUMS.txt"
            entries = {}
            for line in sums.read_text().splitlines():
                digest, name = line.split(maxsplit=1)
                entries[name] = digest
            for suffix in ("linux-amd64", "wasm"):
                name = f"tulipscript-{tag}-{suffix}.tar.gz"
                digest = hashlib.new(algorithm)
                with (directory / name).open("rb") as stream:
                    for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                        digest.update(chunk)
                if entries.get(name) != digest.hexdigest():
                    raise ValueError(f"{name}: {algorithm} mismatch")
        return
    native_patterns = {
        "cfx": ("cfx-ubuntu-x86_64.tar.gz", "cfx-ubuntu-arm64.tar.gz",
                "cfx-debian-x86_64.tar.gz", "cfx-fedora-x86_64.tar.gz",
                "cfx-macos-x86_64.tar.gz", "cfx-macos-arm64.tar.gz", "cfx-windows-x86_64.zip"),
        "termage": tuple(f"termage-{version}-{kind}.tar.gz" for kind in
                         ("amalgamation", "bundle", "linux-x64", "linux-arm64", "macos-x64", "macos-arm64")),
        "table": tuple(f"table-{kind}.tar.gz" for kind in ("linux-x64", "linux-arm64", "macos-x64", "macos-arm64")),
        "tlps": tuple(f"tlps-sdk-{kind}.tar.gz" for kind in
                      ("linux-x64-gnu", "linux-arm64-gnu", "darwin-x64", "darwin-arm64", "win32-x64")),
    }
    for name in native_patterns[project]:
        matches = [p for p in files if p.name == name and p.stat().st_size > 0]
        if len(matches) != 1:
            raise ValueError(f"Expected one nonempty {name}, found {len(matches)}")
    packages = [p for p in files if p.name.endswith(".tgz")]
    if len(packages) != 1:
        raise ValueError(f"Expected one npm tarball, found {len(packages)}")
    manifest = npm_manifest(packages[0])
    if (manifest.get("name"), manifest.get("version")) != (PACKAGES[project], version):
        raise ValueError(f"{packages[0].name}: npm identity mismatch")
    if project in EXTENSIONS:
        seen = set()
        for path in (p for p in files if p.suffix == ".vsix"):
            manifest = zip_json(path, "extension/package.json")
            if (manifest.get("publisher"), manifest.get("name"), manifest.get("version")) != (
                    "nathansan", EXTENSIONS[project], version):
                raise ValueError(f"{path.name}: extension identity mismatch")
            target = path.stem.rsplit("-", 2)
            platform = "-".join(target[-2:])
            if platform not in TARGETS or platform in seen:
                raise ValueError(f"{path.name}: unexpected or duplicate target")
            seen.add(platform)
        if seen != TARGETS:
            raise ValueError(f"Missing VSIX targets: {sorted(TARGETS - seen)}")
    if project == "cfx":
        wheels = [p for p in files if p.suffix == ".whl"]
        if len(wheels) != 5:
            raise ValueError(f"Expected five wheels, found {len(wheels)}")
        for path in wheels:
            with zipfile.ZipFile(path) as archive:
                entries = [n for n in archive.namelist() if n.endswith(".dist-info/METADATA")]
                if len(entries) != 1:
                    raise ValueError(f"{path.name}: invalid wheel metadata")
                metadata = email.message_from_bytes(archive.read(entries[0]))
                if metadata["Name"] != "cfx" or metadata["Version"] != python_version(version):
                    raise ValueError(f"{path.name}: wheel identity mismatch")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", choices=[*PACKAGES, "tulipscript"])
    parser.add_argument("tag")
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    try:
        verify(args.project, args.tag, args.directory)
    except (ValueError, KeyError, OSError, tarfile.TarError, zipfile.BadZipFile) as error:
        parser.exit(1, f"Version verification failed: {error}\n")
    print(f"{args.project} release versions match {args.tag}")

if __name__ == "__main__":
    main()
