# table

A specification-driven library for parsing and encoding CSV and TSV. Independent
implementations are available in C, C++, Rust, and Go, with Python and
JavaScript/TypeScript bindings to the C ABI.

## Features

- Parse CSV and TSV from bytes, readers, or files through the native APIs.
- Access headers and string cells through a semantic table.
- Preserve original source bytes and inspect source spans with a source tree.
- Produce canonical output with explicit header and ragged-row policies.
- Handle structured diagnostics and configure resource limits.

The format follows `table-csv-1.0` and `table-tsv-1.0`. The
[format specification](docs/table-format-specification.md) defines the grammar
and behavior. Cell values are strings and type conversion is left to the caller.

## Quick start

The following Go example parses a CSV with a header. It uses `table-csv-1.0`.
Save it as a Go file and run it from the `go/` module directory with
`go run /path/to/example.go`.

```go
package main

import (
    "fmt"
    "log"
    "table"
)

func main() {
    opts := table.DefaultOptions()
    opts.Mode = table.ModeCsv
    opts.Header = table.HeaderPresent

    t, err := table.Parse([]byte("name,role\nAda,engineer\n"), opts)
    if err != nil {
        log.Fatal(err)
    }

    name, _ := t.Cell(0, 0)
    role, _ := t.Cell(0, 1)
    fmt.Printf("%s: %s\n", name, role)
}
```

Expected stdout

```text
Ada: engineer
```

See the [examples](docs/examples/README.md) for runnable C, C++, Rust, and Go
programs and their expected output.

## Command-line tool

The repository also builds a `table` command that queries CSV and TSV
documents with a jq-like query language and writes JSON, CSV, or TSV. Build it
from the repository root with `make build-cli`; the binary is written to
`build/bin/table`.

```sh
printf 'name,age\nAlice,30\nBob,20\n' | build/bin/table --mode csv --compact '.[] | select(.age == "30")'
```

Expected stdout

```text
{"name":"Alice","age":"30"}
```

See the [command reference](docs/table-cli.md) for options, format modes,
output, limits, and exit statuses, and the
[query language reference](docs/table-cli-query.md) for the supported grammar
and builtins.

## Getting started

Build the native libraries from the repository root with the tools for your
chosen language.

| Language | Requirements | Build command |
| --- | --- | --- |
| C | C11, CMake 3.16 or newer | `make build-c` |
| C++ | C++17, CMake 3.16 or newer | `make build-cpp` |
| Rust | Rust with Cargo, edition 2021 | `make build-rust` |
| Go | Go 1.22 or newer | `make build-go` |

The Go module lives in `go/`. C and C++ headers are in their respective
`include/` directories. The Rust crate is in `rust/`.

For prebuilt C and C++ libraries, run the [installer](scripts/install.sh) from
the repository with `sh scripts/install.sh --version 0.1.0 --prefix /usr/local`.
Omit `--version` to select the latest release. The installer verifies the
archive against `SHA256SUMS` and copies libraries into the prefix's `lib/`
directory. Headers are available in `c/include/` and `cpp/include/`.

Python and JavaScript/TypeScript bindings use the [C ABI](c/include/table_abi.h).
See the [Python binding](bindings/python/README.md) and
[JavaScript/TypeScript binding](bindings/javascript/README.md) guides for
build requirements and API details.

## Testing

From the repository root, run `make test` for native tests and
`make test-spec` for specification tests. Run `make test-bindings` to test
the bindings with their required toolchains installed.

## Documentation

Start with the [documentation index](docs/README.md) for examples and reference material.

- [Format specification](docs/table-format-specification.md)
- [API contract](docs/table-api.md)
- [Binding contract](docs/table-bindings.md)

## License

Licensed under the [Apache License 2.0](LICENSE).

## Local verification

Run `make test` for the language and binding suites. Logs are written to
`build/tests/logs/`. Set `VERBOSE=1` to stream output. Before pushing, run `make test && make ci`. The CI target runs host-compatible
build, vet, and release checks without repeating the full test suite.
It verifies the native archive and installer, compiles native consumers, and
packs and tests the npm package in an isolated offline consumer. Artifacts and
logs are retained under `build/ci/`. The npm release package currently requires
Linux x64.
