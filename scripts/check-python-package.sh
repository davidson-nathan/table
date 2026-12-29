#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
mkdir -p "$root/build/python"
work=$(mktemp -d "$root/build/python/package-check.XXXXXXXX")
mkdir -p "$work/tmp"
export TMPDIR="$work/tmp" PIP_CACHE_DIR="$work/pip-cache" PYTHONDONTWRITEBYTECODE=1
python3 -B "$root/scripts/stage-bindings.py" python
printf 'Python package check directory: %s\n' "$work"

python3 -m venv "$work/venv"
python="$work/venv/bin/python"
"$python" -m pip install --upgrade build
"$python" -m build --outdir "$work/dist" "$root/build/python/package-source"

# Exercise both the wheel and the source archive without importing the checkout.
cd "$work"
"$python" -m pip install --no-deps "$work"/dist/*.whl
"$python" -I -B -m unittest discover -s "$root/bindings/python/tests"
"$python" -m pip install --force-reinstall --no-deps "$work"/dist/*.tar.gz
"$python" -I -B -c 'import table; assert table.Table.parse(b"a,b\n").cell_text(0, 0) == "a"'

# Clone the committed checkout through pip's Git subdirectory installer.
git_url=$(python3 -c 'import pathlib, sys; print(pathlib.Path(sys.argv[1]).as_uri())' "$root")
revision=$(git -C "$root" rev-parse HEAD)
"$python" -m pip install --force-reinstall --no-deps "git+$git_url@$revision#subdirectory=bindings/python"
"$python" -I -B -m unittest discover -s "$root/bindings/python/tests"
