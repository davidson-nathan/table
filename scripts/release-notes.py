#!/usr/bin/env python3
"""Print the requested version section from the root changelog."""

import re
import sys
from pathlib import Path


def main():
    if len(sys.argv) != 2:
        sys.exit("Usage: release-notes.py X.Y.Z[-prerelease]")

    version = sys.argv[1]
    changelog = Path(__file__).resolve().parent.parent / "CHANGELOG.md"
    try:
        lines = changelog.read_text(encoding="utf-8").splitlines()
    except OSError as error:
        sys.exit(f"Cannot read {changelog.name}: {error}")

    heading = re.compile(r"^##\s+\[?v?" + re.escape(version) + r"\]?(?=\s|$)")
    matches = [index for index, line in enumerate(lines) if heading.match(line)]
    if len(matches) != 1:
        sys.exit(f"Expected one changelog section for {version}, found {len(matches)}")

    start = matches[0] + 1
    end = next(
        (index for index in range(start, len(lines)) if re.match(r"^##\s+", lines[index])),
        len(lines),
    )
    notes = "\n".join(lines[start:end]).strip()
    if not notes:
        sys.exit(f"Changelog section for {version} is empty")
    print(notes)


if __name__ == "__main__":
    main()
