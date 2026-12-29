#!/bin/sh
set -eu

usage() {
    echo 'Usage: install.sh [--version vX.Y.Z] [--prefix DIR]'
    echo 'Installs compiled table libraries from GitHub Releases.'
    echo 'Defaults to the latest release and /usr/local.'
}

version=latest
prefix=/usr/local
while [ "$#" -gt 0 ]; do
    case "$1" in
        --version|--prefix)
            if [ "$#" -lt 2 ] || [ -z "$2" ]; then
                usage >&2
                exit 1
            fi
            case "$1" in
                --version) version=$2 ;;
                --prefix) prefix=$2 ;;
            esac
            shift 2 ;;
        --help|-h) usage; exit 0 ;;
        *) usage >&2; exit 1 ;;
    esac
done

case "$(uname -s)" in
    Linux) os=linux; extension=so ;;
    Darwin) os=macos; extension=dylib ;;
    *) echo 'table: unsupported operating system' >&2; exit 1 ;;
esac
case "$(uname -m)" in
    x86_64|amd64) arch=x64 ;;
    aarch64|arm64) arch=arm64 ;;
    *) echo 'table: unsupported architecture' >&2; exit 1 ;;
esac

case "$version" in
    latest) base=https://github.com/davidson-nathan/table/releases/latest/download ;;
    *)
        case "$version" in v*) ;; *) version=v$version ;; esac
        case "$version" in *[!a-zA-Z0-9.-]*|v) echo 'table: invalid release tag' >&2; exit 1 ;; esac
        base=https://github.com/davidson-nathan/table/releases/download/$version ;;
esac
archive=table-$os-$arch.tar.gz
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
curl -fLsS "$base/$archive" -o "$work/$archive"
curl -fLsS "$base/SHA256SUMS" -o "$work/SHA256SUMS"
expected=$(awk -v name="$archive" '$2 == name { print $1 }' "$work/SHA256SUMS")
case "$expected" in ''|*[!a-fA-F0-9]*) echo 'table: invalid checksum entry' >&2; exit 1 ;; esac
[ "${#expected}" -eq 64 ] || { echo 'table: invalid checksum length' >&2; exit 1; }
if command -v sha256sum >/dev/null 2>&1; then
    actual=$(sha256sum "$work/$archive" | awk '{print $1}')
else
    actual=$(shasum -a 256 "$work/$archive" | awk '{print $1}')
fi
[ "$actual" = "$expected" ] || { echo 'table: checksum mismatch' >&2; exit 1; }

mkdir "$work/lib"
for library in libtable_c.a libtable_cpp.a "libtable_abi.$extension"; do
    tar -xOzf "$work/$archive" "./lib/$library" > "$work/lib/$library"
    [ -s "$work/lib/$library" ] || { echo 'table: empty library' >&2; exit 1; }
done
mkdir -p "$prefix/lib"
for library in libtable_c.a libtable_cpp.a "libtable_abi.$extension"; do
    cp "$work/lib/$library" "$prefix/lib/$library"
done
printf 'Installed table libraries in %s/lib\n' "$prefix"
