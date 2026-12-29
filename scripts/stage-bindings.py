#!/usr/bin/env python3
"""Prepare binding packages under build without writing into the source tree."""

import json
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"


def copy_file(source, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, destination)


def copy_tree(source, destination):
    shutil.copytree(source, destination, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))


def stage_javascript():
    source = ROOT / "bindings/javascript"
    destination = BUILD / "bindings/javascript"
    for name in ("src", "test", "test-ts", "scripts"):
        copy_tree(source / name, destination / name)
    for path in source.glob("tsconfig*.json"):
        config = json.loads(path.read_text())
        options = config.get("compilerOptions", {})
        if "outDir" in options:
            options["outDir"] = Path(options["outDir"]).name
        if "paths" in options:
            options["paths"]["@nathansan/table"] = ["./lib/index.d.ts"]
        destination.mkdir(parents=True, exist_ok=True)
        (destination / path.name).write_text(json.dumps(config, indent=2) + "\n")
    for name in ("README.md", "LICENSE"):
        copy_file(source / name, destination / name)
    # These checked-in runtime files are inputs to the package build.
    for name in ("native.js", "native.d.ts", "portable/table_wasm.mjs", "portable/table_wasm.wasm"):
        copy_file(source / "lib" / name, destination / "lib" / name)
    copy_file(source / "src/portable/table_wasm.d.mts",
              destination / "lib/portable/table_wasm.d.mts")
    package = json.loads((source / "package.json").read_text())
    package["scripts"] = {key: value for key, value in package["scripts"].items()
                          if key in ("prepack", "test:wasm")}
    package["scripts"]["test:wasm"] = "node scripts/test-wasm.mjs"
    destination.mkdir(parents=True, exist_ok=True)
    (destination / "package.json").write_text(json.dumps(package, indent=2) + "\n")
    copy_tree(ROOT / "tests/fixtures/spec", BUILD / "tests/fixtures/spec")


def stage_python():
    source = ROOT / "bindings/python"
    destination = BUILD / "python/package-source"
    for name in ("pyproject.toml", "setup.py", "MANIFEST.in", "LICENSE", "README.md"):
        copy_file(source / name, destination / name)
    for name in ("src", "csrc"):
        copy_tree(source / name, destination / name)
    for name in ("__init__.py", "py.typed"):
        copy_file(source / "table" / name, destination / "table" / name)


if __name__ == "__main__":
    if sys.argv[1:] == ["javascript"]:
        stage_javascript()
    elif sys.argv[1:] == ["python"]:
        stage_python()
    else:
        raise SystemExit("usage: stage-bindings.py {javascript|python}")
