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

Build the C ABI shared library first. The root Makefile provides the binding
targets, and each per-language target guards its own toolchain:

```sh
make build-bindings-python
make test-bindings-python
make build-bindings-javascript
make test-bindings-javascript
make test-bindings-javascript-asan
```

The aggregates require the complete toolchain, so a missing tool fails the
target instead of skipping a language:

```sh
make check-binding-toolchains
make build-bindings
make test-bindings
make check-bindings
```

The `@nathansan/table` npm package provides the runtime API and TypeScript
declarations to JavaScript and TypeScript consumers. TypeScript imports the
same package root, `@nathansan/table`, and resolves the bundled declarations.
The first manual release, version `0.1.0`, supports Linux x64 only and declares
`os: ["linux"]` and `cpu: ["x64"]`. Other platforms require a separately built
native addon and `table_abi` shared library and are not part of this release.
The native addon and the `table_abi` shared library are platform artifacts, so
both must be built for the target platform (Linux x64 for the first release)
before tests or packing:

```sh
npm --prefix bindings/javascript run build
npm --prefix bindings/javascript test
(cd bindings/javascript && npm pack)
```

`npm test` rebuilds the native artifacts and declarations, runs the JavaScript
and TypeScript tests, and then compiles the negative type fixture, which must
fail. `npm pack` runs `prepack`, which rebuilds the declarations and rejects the
archive when `lib/index.js`, `lib/index.d.ts`, `lib/table_node.node`, or the
platform's `libtable_abi` shared library is missing. Package tests resolve the
package's own root entry, so no registry install or sibling package dependency
is required. No binding installs a toolchain.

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

Nothing is treated as a NUL-terminated string, and embedded NUL bytes survive
round trips. There is no implicit UTF-8 decode. Text accessors (`cell_text`,
`column_text`, `cellText`, `columnNameText`) decode explicitly and raise on
malformed UTF-8, while malformed input stays representable as bytes.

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
delimiter and mode selection, header handling, and ragged-row policy. All 14
`TableLimits` fields are settable. An explicit zero keeps the ABI's zero
semantics for that field and is distinct from leaving it at its default. Unset
fields keep the ABI defaults.

## Supported platforms

The Python binding supports Linux and macOS. The `@nathansan/table` npm package
supports Linux x64 only for its first manual release (`0.1.0`), and its package
metadata declares `os: ["linux"]` and `cpu: ["x64"]`. Other platforms require a
separately built native addon and `table_abi` shared library and are not part of
this release. Windows is not supported in this delivery. Node.js 18 or newer is
required. The Node addon must be compiled against the installed Node headers
and uses Node-API only.
`TableReader` callback streaming is not exposed; the bindings provide buffer,
file, and lossless entry points.

## Examples

The runnable examples parse the shared input
[`docs/examples/input.csv`](examples/input.csv) with `header: present` and
print the same semantic values. Run them from the repository root after the
corresponding binding is built.

### Python

```python
import table

options = table.Options(mode="csv", header=True)
with table.Table.parse_file("docs/examples/input.csv", options) as parsed:
    print("abi_version:", table.abi_version())
    print("rows:", parsed.row_count, "columns:", parsed.column_count)
    print("column[2]:", parsed.column_text(2))
    print("cell[0][2]:", parsed.cell_text(0, 2))
    print("cell[1][2]:", parsed.cell_text(1, 2) or "<empty>")
    print("canonical:", parsed.canonical_bytes())
```

Command:

```sh
PYTHONPATH=bindings/python python3 example.py
```

Expected stdout:

```text
abi_version: 1.0
rows: 2 columns: 3
column[2]: note
cell[0][2]: first, programmer
cell[1][2]: <empty>
canonical: b'name,role,note\nAda Lovelace,engineer,"first, programmer"\nGrace Hopper,admiral,\n'
```

### JavaScript

```js
const path = require('node:path');
const { Table, abiVersion } = require(path.resolve('bindings/javascript/lib'));

const options = { mode: 'csv', header: 'present' };
const table = Table.parseFile('docs/examples/input.csv', options);
console.log('abi_version:', abiVersion());
console.log('rows:', table.rowCount, 'columns:', table.columnCount);
console.log('column[2]:', table.columnNameText(2));
console.log('cell[0][2]:', table.cellText(0, 2));
console.log('cell[1][2]:', table.cellText(1, 2) || '<empty>');
console.log('canonical:', JSON.stringify(Buffer.from(table.canonicalBytes()).toString()));
table.close();
```

Command:

```sh
node example.js
```

Expected stdout:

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

```ts
import { Table, abiVersion } from '@nathansan/table';

const options = { mode: 'csv' as const, header: 'present' as const };
const table = Table.parseFile('docs/examples/input.csv', options);
console.log('abi_version:', abiVersion());
console.log('rows:', table.rowCount, 'columns:', table.columnCount);
console.log('column[2]:', table.columnNameText(2));
console.log('cell[0][2]:', table.cellText(0, 2));
console.log('canonical:', table.canonicalBytes());
table.close();
```

Command, run from the repository root after saving the example as
`/tmp/opencode/ts-example/example.ts`:

```sh
mkdir -p /tmp/opencode/ts-example/node_modules/@nathansan
ln -sfn "$PWD/bindings/javascript" /tmp/opencode/ts-example/node_modules/@nathansan/table
tsc --target ES2022 --module Node16 --moduleResolution Node16 --strict \
  --skipLibCheck --outDir /tmp/opencode/ts-example/dist \
  /tmp/opencode/ts-example/example.ts
node /tmp/opencode/ts-example/dist/example.js
```

Expected stdout:

```text
abi_version: 1.0
rows: 2n columns: 3n
column[2]: note
cell[0][2]: first, programmer
canonical: Uint8Array(79) [
  110,  97, 109, 101,  44, 114, 111, 108, 101,  44, 110, 111,
  116, 101,  10,  65, 100,  97,  32,  76, 111, 118, 101, 108,
   97,  99, 101,  44, 101, 110, 103, 105, 110, 101, 101, 114,
   44,  34, 102, 105, 114, 115, 116,  44,  32, 112, 114, 111,
  103, 114,  97, 109, 109, 101, 114,  34,  10,  71, 114,  97,
   99, 101,  32,  72, 111, 112, 112, 101, 114,  44,  97, 100,
  109, 105, 114,  97, 108,  44,  10
]
```

`canonicalBytes()` returns a `Uint8Array`, so the last line prints byte values.
Decode it with `Buffer.from(table.canonicalBytes()).toString()` or
`new TextDecoder().decode(table.canonicalBytes())` for text.

## Specification parity

Each binding runs the shared cases under
`tests/fixtures/spec/{csv,tsv}/{valid,invalid,canonical,limits}` through
`make test-bindings-spec`. Fixtures are read at test time and are never copied
into a package. Expected companion files come from the specification, not from
any binding.

## Further reading

- [`bindings/README.md`](../bindings/README.md): shared ABI boundary and
  conversion contract.
- [`bindings/python/README.md`](../bindings/python/README.md): Python API.
- [`bindings/javascript/README.md`](../bindings/javascript/README.md):
  JavaScript and TypeScript API.
- [`docs/table-api.md`](table-api.md): AST-level `Table` and CST `SourceTree`
  contract.

Last reviewed: 2026-12-19
