#!/usr/bin/env python3
"""Synchronize the Python package's bundled C sources with the canonical C library."""

import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PACKAGE = ROOT / "bindings" / "python"
SOURCES = {
    "table.c": ROOT / "c/src/table.c",
    "table_alloc.c": ROOT / "c/src/table_alloc.c",
    "table_abi.c": ROOT / "c/src/table_abi.c",
    "table_internal.h": ROOT / "c/src/table_internal.h",
    "table.h": ROOT / "c/include/table.h",
    "table_abi.h": ROOT / "c/include/table_abi.h",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="report differences without writing")
    args = parser.parse_args()
    files = {PACKAGE / "csrc" / name: source for name, source in SOURCES.items()}
    files[PACKAGE / "LICENSE"] = ROOT / "LICENSE"
    stale = [target for target, source in files.items()
             if not target.is_file() or target.read_bytes() != source.read_bytes()]
    if args.check:
        for target in stale:
            print(f"Out of sync: {target.relative_to(ROOT)}")
        return bool(stale)
    for target in stale:
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(files[target].read_bytes())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
