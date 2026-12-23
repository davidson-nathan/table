# Table Bindings

The Python package and the unified JavaScript/TypeScript package under
`bindings/` expose the `table` library to host languages through the stable C
ABI. This guide covers
the boundary, the conversion contract, installation, and runnable examples. The
shared contract is owned by [`bindings/README.md`](../bindings/README.md), and
the ABI itself is declared in `c/include/table_abi.h`.

The format authority for every example is
[`docs/table-format-specification.md`](table-format-specification.md). The
examples use specification version `table-csv-1.0`. No binding defines or
interprets the CSV/TSV grammar; each one forwards bytes to the native library.

## Boundary

- Bindings consume only the stable C ABI at version `1.0`
  (`TABLE_ABI_VERSION_MAJOR` and `TABLE_ABI_VERSION_MINOR`), declared in
  `c/include/table_abi.h`.
- Each binding links only the `table_abi` library and includes only the public
  ABI header. No binding includes `c/src/table_internal.h` or copies parser,
  encoder, or CST source from a native implementation.
- ABI handles stay opaque. Binding users never see a concrete C struct.
- Each binding owns its conversion, lifetime, error, threading, and package-test
  layers.
- The CSV/TSV grammar stays in `docs/table-format-specification.md`. The ABI
  contract defines observable API behavior, not format behavior.

The native implementations in `c/`, `cpp/`, `rust/`, and `go/` are independent
of the bindings. C++, Rust, and Go do not consume the C ABI.

## Installation and build

The Python binding requires a built native extension. From the repository root:

```sh
make build-bindings-python
```

For a source build of the JavaScript and TypeScript binding:

```sh
make build-bindings-javascript
```

The `@nathansan/table` package provides the JavaScript runtime and TypeScript
declarations through the same package root. See the [package guide](../bindings/javascript/README.md)
for installation and platform requirements.

## Conversion and ownership contract

This section summarizes [`bindings/README.md`](../bindings/README.md). That
document and `c/include/table_abi.h` are authoritative for the full contract.

### Bytes

`TableString`, `TableBytes`, source spans, and source identity cross the
boundary as length-aware byte sequences:

| Host | Byte type |
| --- | --- |
| Python | `bytes` |
| JavaScript / TypeScript | `Uint8Array` |

Byte inputs use explicit lengths and are passed to the native parser without
implicit UTF-8 decoding. The format specification rejects invalid UTF-8 and
forbidden controls, including NUL. Text accessors (`cell_text`, `column_text`,
`cellText`, `columnNameText`) decode explicitly.

### 64-bit values

`size_t`, `uint64_t`, and `int64_t` map to Python `int` and JavaScript `BigInt`
(typed as `bigint` in TypeScript). A convenience accessor that returns a host
`number` (the `*Number` getters) range-checks the value and throws when it is
not exactly representable. No 64-bit value is rounded through a double.

### Ownership

Every ABI handle is owned by exactly one host wrapper. A wrapper refuses use
after it is closed, and `close()` is idempotent where the host language offers
deterministic disposal. Finalizers are a last-resort safety net, never the
primary release path.

The borrowed `Table` view of a `SourceTree` is a host wrapper that keeps the
owning `SourceTree` alive. ABI-borrowed pointers are copied into host-owned
values before the owning `Table` or `SourceTree` can change or be destroyed.

### Errors

Every non-OK status maps to a host exception carrying the status name, the
category name, the message, and any available position, record, field, limit,
widths, first occurrence, expected, or actual values. A status-only failure
still produces an exception with the status and category names.
`TABLE_STATUS_EOF` is not an error; it maps to iterator completion.

Python raises `TableError` with `status`, `category`, `message`, and a `details`
dictionary. The Node addon throws the runtime `TableError`, which extends
`Error`, preserves the original failure as `cause`, carries `status` and
`category` properties plus the available structured details, and exposes a
discriminated `details` array. The TypeScript declarations type that same class
and its detail union.

### Threading

Native handles are not thread-safe. One handle is used by one thread at a time,
or by callers that provide external synchronization. The Python binding releases
the GIL only around ABI calls that touch no Python object and keeps borrowed
buffers owned by the Python side for the whole call. The Node addon is
synchronous and keeps no global mutable state.

### Options and limits

The full `TableOptions` is settable from each host language, including
mode selection, header handling, and ragged-row policy. All 14
`TableLimits` fields are settable. A zero limit selects the documented finite default for that field. Unset
fields keep the ABI defaults.

## Supported platforms

The Python binding supports Linux and macOS. The JavaScript and TypeScript
package supports Linux x64 with Node.js 18 or newer. The Node addon requires
installed Node headers when building from source.

The bindings provide buffer, file, and lossless entry points. They do not expose
the `TableReader` callback API.

## Examples

The examples use `table-csv-1.0` and parse the shared input
[`docs/examples/input.csv`](examples/input.csv) with `header: present` and
print selected semantic values. Run them from the repository root after the
corresponding binding is built.

### Python

[View the Python example](examples/python/example.py).

Run from the repository root

```sh
PYTHONPATH=bindings/python python3 docs/examples/python/example.py
```

Expected stdout

```text
abi_version: 1.0
rows: 2 columns: 3
column[2]: note
cell[0][2]: first, programmer
cell[1][2]: <empty>
canonical: b'name,role,note\nAda Lovelace,engineer,"first, programmer"\nGrace Hopper,admiral,\n'
```

### JavaScript

[View the JavaScript example](examples/javascript/example.js).

Run from the repository root

```sh
node docs/examples/javascript/example.js
```

Expected stdout

```text
abi_version: 1.0
rows: 2n columns: 3n
column[2]: note
cell[0][2]: first, programmer
cell[1][2]: <empty>
canonical: "name,role,note\nAda Lovelace,engineer,\"first, programmer\"\nGrace Hopper,admiral,\n"
```

The counts print as BigInt (`2n`, `3n`) because `rowCount` and `columnCount` are
`BigInt` values. Use the `rowCountNumber` and `columnCountNumber` getters for
range-checked `number` values.

### TypeScript

This example imports the shared package root:

[View the TypeScript example](examples/typescript/example.ts).

Run from the repository root after building the binding. The temporary
directory provides package resolution for the standalone TypeScript example.
This command requires Node.js and the TypeScript compiler (`tsc`).

```sh
example_dir=$(mktemp -d)
mkdir -p "$example_dir/node_modules/@nathansan"
ln -s "$PWD/bindings/javascript" "$example_dir/node_modules/@nathansan/table"
cp docs/examples/typescript/example.ts "$example_dir/example.ts"
tsc --target ES2022 --module Node16 --moduleResolution Node16 --strict \
  --skipLibCheck --outDir "$example_dir/dist" "$example_dir/example.ts"
node "$example_dir/dist/example.js"
```

Expected stdout

```text
abi_version: 1.0
rows: 2n columns: 3n
column[2]: note
cell[0][2]: first, programmer
cell[1][2]: <empty>
canonical: "name,role,note\nAda Lovelace,engineer,\"first, programmer\"\nGrace Hopper,admiral,\n"
```

## Specification parity

Run `make test-bindings-spec` from the repository root to check the shared cases
under `tests/fixtures/spec/{csv,tsv}/{valid,invalid,canonical,limits}`. Fixtures
are read at test time and are never copied into a package. Expected companion files come from the specification, not from
any binding.

## Further reading

- [`bindings/README.md`](../bindings/README.md): shared ABI boundary and
  conversion contract.
- [`bindings/python/README.md`](../bindings/python/README.md): Python API.
- [`bindings/javascript/README.md`](../bindings/javascript/README.md):
  JavaScript and TypeScript API.
- [`docs/table-api.md`](table-api.md): AST-level `Table` and CST `SourceTree`
  contract.

Last reviewed: 2026-12-23
