# Documentation examples

Examples for C, C++, Rust, Go, Python, JavaScript, and TypeScript use the
same CSV input and demonstrate table access and canonical encoding.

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

The C, C++, Rust, and Go programs write the same stable text format to stdout. Indexes are
zero-based decimal numbers with no padding. There is one LF after every line and
no extra line.

For the shared input, the expected output of these four languages is:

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

## Language examples

- [C](c/example.c) and [C guide](../languages/c.md)
- [C++](cpp/example.cpp) and [C++ guide](../languages/cpp.md)
- [Rust](rust/example.rs) and [Rust guide](../languages/rust.md)
- [Go](go/example.go) and [Go guide](../languages/go.md)

Run each program from the repository root so it can find
`docs/examples/input.csv`.

## Binding examples

The [binding guide](../table-bindings.md#examples) provides commands and expected
output for [Python](python/example.py), [JavaScript](javascript/example.js), and
[TypeScript](typescript/example.ts).

For a browser and worker WebAssembly setup, see the
[browser guide](../table-browser.md) and [browser example](browser/index.html).
