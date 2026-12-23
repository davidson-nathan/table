#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

case "${1:-}" in
  native)
    test -z "$(gofmt -l go cmd)" || { echo "Go files need formatting" >&2; exit 1; }
    cargo fmt --manifest-path rust/Cargo.toml -- --check
    make build test-native test-spec vet
    ;;
  python)
    make build-bindings-python test-bindings-python
    ;;
  node)
    make build-bindings-javascript test-bindings-javascript
    ;;
  contract)
    make test-bindings-spec ci-package
    ;;
  bindings)
    make check-bindings
    ;;
  fuzz)
    make test-c test-cpp test-rust
    for target in FuzzLexer FuzzParser FuzzMarshal; do
      go -C go test ./tests/fuzz -run '^$' -fuzz "^$target$" -fuzztime=30s -parallel=2
    done
    ;;
  *)
    echo "Usage: $0 {native|python|node|contract|bindings|fuzz}" >&2
    exit 2
    ;;
esac
