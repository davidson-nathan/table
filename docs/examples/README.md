# Documentation examples

Runnable examples for the C, C++, Rust, and Go implementations. Every example
uses the public API of its language only. All examples are built against
`table-csv-1.0` from `docs/table-format-specification.md`.

## Shared input

`input.csv` is the only input:

```csv
name,role,note
Ada Lovelace,engineer,"first, programmer"
Grace Hopper,admiral,
```

It has a header row, two data rows, a quoted field containing a comma, and a
trailing empty field.

Every example parses `input.csv` in concrete CSV mode with header-present
interpretation and the strict ragged policy. Run every command from the
repository root so that the relative path `docs/examples/input.csv` resolves.

## Output format

All four programs write the same stable text format to stdout. Indexes are
zero-based decimal numbers with no padding. There is one LF after every line and
no extra line.

For the shared input, the expected output of all four languages is:

```text
header_count: 3
column[0]: name
column[1]: role
column[2]: note
cell[0][0]: Ada Lovelace
cell[0][1]: engineer
cell[0][2]: first, programmer
cell[1][0]: Grace Hopper
cell[1][1]: admiral
cell[1][2]: <empty>
canonical: "name,role,note\nAda Lovelace,engineer,\"first, programmer\"\nGrace Hopper,admiral,\n"
```

This expected output was verified on 2026-12-19 for the C, C++, Rust, and Go
examples against specification version `table-csv-1.0`.

Rules:

- `header_count` is the effective column count.
- One `column` line is printed per column, in column order.
- One `cell` line is printed per data cell, in row-major order.
- `<cell-value>` is `<empty>` when the decoded cell is the empty string.
  Otherwise it is the exact decoded UTF-8 cell text.
- `<escaped-canonical-bytes>` is the canonical output rendered on one line:
  backslash becomes `\\`, double quote becomes `\"`, LF becomes `\n`, CR becomes
  `\r`, horizontal tab becomes `\t`. Every other byte is written unchanged.
- The surrounding double quotes after `canonical: ` are part of the format and
  are not content.

## C

```sh
mkdir -p /tmp/table-examples/c
cc -std=c11 -Wall -Wextra -Wpedantic -Ic/include \
  docs/examples/c/example.c c/src/table.c c/src/table_alloc.c \
  -o /tmp/table-examples/c/example
/tmp/table-examples/c/example
```

## C++

```sh
mkdir -p /tmp/table-examples/cpp
c++ -std=c++17 -Wall -Wextra -Wpedantic -Icpp/include \
  docs/examples/cpp/example.cpp cpp/src/table.cpp \
  -o /tmp/table-examples/cpp/example
/tmp/table-examples/cpp/example
```

## Rust

The library is built once with Cargo, then the single example file is compiled
with `rustc` against the produced rlib.

```sh
cargo build --offline --lib --manifest-path rust/Cargo.toml
mkdir -p /tmp/table-examples/rust
rustc --edition 2021 -L rust/target/debug \
  --extern table=rust/target/debug/libtable.rlib \
  docs/examples/rust/example.rs -o /tmp/table-examples/rust/example
/tmp/table-examples/rust/example
```

## Go

The example imports the `table` module, so it is built from inside the nested Go
module.

```sh
mkdir -p /tmp/table-examples/go
(cd go && GOTOOLCHAIN=local go build -o /tmp/table-examples/go/example ../docs/examples/go/example.go)
/tmp/table-examples/go/example
```

## Captured stdout

Each example was run once from the repository root on 2026-12-19 and its stdout
captured verbatim. The four captures are byte-identical.

Last reviewed: 2026-12-23


## Binding examples

The [binding guide](../table-bindings.md#examples) provides commands and expected
output for [Python](python/example.py), [JavaScript](javascript/example.js), and
[TypeScript](typescript/example.ts).
