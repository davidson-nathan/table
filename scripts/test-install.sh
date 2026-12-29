#!/bin/sh
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$root/build/tests/install"
work=$(mktemp -d "$root/build/tests/install/run.XXXXXX")
export TMPDIR="$work"
trap 'exit 1' HUP INT TERM
case "$(uname -s)" in
    Linux) os=linux; extension=so ;;
    Darwin) os=macos; extension=dylib ;;
    *) echo 'table: unsupported test platform' >&2; exit 1 ;;
esac
case "$(uname -m)" in
    x86_64|amd64) arch=x64 ;;
    aarch64|arm64) arch=arm64 ;;
    *) echo 'table: unsupported test architecture' >&2; exit 1 ;;
esac
archive=table-$os-$arch.tar.gz
mkdir -p "$work/bin" "$work/downloads" "$work/package/lib"
for library in libtable_c.a libtable_cpp.a "libtable_abi.$extension"; do
    printf 'test library %s\n' "$library" > "$work/package/lib/$library"
done
if [ "$#" -eq 1 ]; then
    cp "$1" "$work/downloads/$archive"
else
    cp "$root/LICENSE" "$work/package/LICENSE"
    tar -czf "$work/downloads/$archive" -C "$work/package" .
fi
tar -tzf "$work/downloads/$archive" | while IFS= read -r entry; do
    case "$entry" in
        ./|./lib/|./LICENSE|./lib/libtable_c.a|./lib/libtable_cpp.a|"./lib/libtable_abi.$extension") ;;
        *) echo "table: unexpected archive entry: $entry" >&2; exit 1 ;;
    esac
done
if command -v sha256sum >/dev/null 2>&1; then
    (cd "$work/downloads" && sha256sum "$archive" > SHA256SUMS)
else
    (cd "$work/downloads" && shasum -a 256 "$archive" > SHA256SUMS)
fi

# Serve local fixtures in place of downloading release assets.
cat > "$work/bin/curl" <<'MOCK'
#!/bin/sh
set -eu
[ "$#" -eq 4 ] && [ "$1" = -fLsS ] && [ "$3" = -o ]
case "$2" in
    "https://github.com/davidson-nathan/table/releases/$INSTALL_TEST_ROUTE/"*) ;;
    *) exit 1 ;;
esac
cp "$(dirname "$0")/../downloads/${2##*/}" "$4"
MOCK
chmod +x "$work/bin/curl"
export INSTALL_TEST_ROUTE=download/v1.2.3
PATH="$work/bin:/usr/bin:/bin:/usr/sbin:/sbin" sh "$root/scripts/install.sh" \
    --version 1.2.3 --prefix "$work/prefix"
INSTALL_TEST_ROUTE=latest/download PATH="$work/bin:/usr/bin:/bin:/usr/sbin:/sbin" \
    sh "$root/scripts/install.sh" --prefix "$work/latest"
for library in libtable_c.a libtable_cpp.a "libtable_abi.$extension"; do
    tar -xOzf "$work/downloads/$archive" "./lib/$library" > "$work/expected"
    cmp "$work/expected" "$work/prefix/lib/$library"
    cmp "$work/expected" "$work/latest/lib/$library"
done
printf 'corrupted\n' >> "$work/downloads/$archive"
if PATH="$work/bin:/usr/bin:/bin:/usr/sbin:/sbin" sh "$root/scripts/install.sh" \
    --version v1.2.3 --prefix "$work/rejected" 2>/dev/null; then
    echo 'table: installer accepted a corrupted archive' >&2
    exit 1
fi
[ ! -e "$work/rejected" ]
echo 'Installer checks passed'
