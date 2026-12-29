#!/usr/bin/env bash
# Build and verify host release artifacts without publishing.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
mode=${1:-all}
case "$mode" in all|native|package) ;; *) echo "usage: $0 [all|native|package]" >&2; exit 2 ;; esac
mkdir -p build/ci
run=$(mktemp -d "$root/build/ci/run.XXXXXX")
consumer="$run/consumer"
mkdir -p "$run/logs" "$run/packages" "$consumer" "$run/tmp"
export TMPDIR="$run/tmp"

check() {
  local name=$1
  shift
  local start=$SECONDS
  "$@" >"$run/logs/$name.log" 2>&1 &
  local pid=$!
  if wait "$pid"; then
    printf ' %-20s PASS %5ss\n' "$name" "$((SECONDS - start))"
  else
    printf ' %-20s FAIL (log: %s)\n' "$name" "$run/logs/$name.log" >&2
    tail -n 40 "$run/logs/$name.log" >&2
    return 1
  fi
}

checksum() {
  (cd "$run/packages" && shasum -a 256 "$(basename "$1")" >"$(basename "$1").sha256" &&
    shasum -a 256 -c "$(basename "$1").sha256")
}

package_consumer() {
  [[ $(node -p 'process.platform + "-" + process.arch') == linux-x64 ]] || { echo "Table npm release package requires Linux x64"; return 1; }
  npm pack "$root/build/bindings/javascript" --offline --pack-destination "$run/packages"
  local archives=("$run/packages/"*.tgz)
  [[ ${#archives[@]} == 1 && -s ${archives[0]} ]]
  local version package
  version=$(node -p "require('./build/bindings/javascript/package.json').version")
  package="$run/packages/table-npm-$version.tgz"
  mv -- "${archives[0]}" "$package"
  checksum "$package"
  printf '{"private":true,"type":"module"}\n' > "$consumer/package.json"
  cp "$root/docs/examples/typescript/example.ts" "$consumer/example.mts"
  (
    cd "$consumer"
    npm install --offline --ignore-scripts --no-save --package-lock=false --no-audit --no-fund "$package"
    tsc --strict --target ES2022 --lib ES2022,DOM --module NodeNext --moduleResolution NodeNext --outDir out example.mts
    cd "$root"
    node "$consumer/out/example.mjs" > "$run/npm-example.stdout"
  )
  node docs/examples/javascript/example.js > "$run/javascript-example.stdout"
  diff -u "$run/javascript-example.stdout" "$run/npm-example.stdout"
}

native_consumer() {
  local os arch extension
  case $(uname -s) in Linux) os=linux; extension=so ;; Darwin) os=macos; extension=dylib ;; *) echo "Unsupported host"; return 1 ;; esac
  case $(uname -m) in x86_64|amd64) arch=x64 ;; aarch64|arm64) arch=arm64 ;; *) echo "Unsupported architecture"; return 1 ;; esac
  cmake -S c -B "$run/build-c" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
  cmake --build "$run/build-c" --config Release
  cmake -S cpp -B "$run/build-cpp" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
  cmake --build "$run/build-cpp" --config Release
  mkdir -p "$run/native/lib" "$run/extracted"
  cp LICENSE "$run/native/"
  cp "$run/build-c/libtable_c.a" "$run/build-c/libtable_abi.$extension" \
    "$run/build-cpp/libtable_cpp.a" "$run/native/lib/"
  local archive="$run/packages/table-$os-$arch.tar.gz"
  tar -czf "$archive" -C "$run/native" .
  checksum "$archive"
  sh scripts/test-install.sh "$archive"
  tar -xzf "$archive" -C "$run/extracted"
  local lib="$run/extracted/lib"
  # Public examples use the checkout headers and the extracted release libraries.
  python3 - "$lib/libtable_abi.$extension" <<'PYTHON'
import ctypes
import sys

library = ctypes.CDLL(sys.argv[1])
library.table_abi_version.restype = ctypes.c_uint32
if library.table_abi_version() != 1 << 16:
    raise SystemExit("Unexpected table ABI version")
PYTHON
  cc -std=c11 -Ic/include docs/examples/c/example.c "$lib/libtable_c.a" -o "$run/c-consumer"
  c++ -std=c++17 -Icpp/include docs/examples/cpp/example.cpp "$lib/libtable_cpp.a" -o "$run/cpp-consumer"
  "$run/c-consumer" > "$run/c.stdout"
  "$run/cpp-consumer" > "$run/cpp.stdout"
  diff -u "$run/c.stdout" "$run/cpp.stdout"
}

printf 'Table release checks\n'
if [[ $mode == all || $mode == native ]]; then
  check native-sdk native_consumer
fi
if [[ $mode == all || $mode == package ]]; then
  check npm-consumer package_consumer
fi
printf ' Artifacts            %s\n' "$run"
