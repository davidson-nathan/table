# Table Bindings

This guide covers installation, byte conversion, errors, and resource
lifecycle for Python and JavaScript/TypeScript. See the
[CSV and TSV guide](table-format-specification.md) for input rules.

## Installation

For Python 3.10 or newer, install from Git with a C compiler available.

```sh
python -m pip install "git+https://github.com/davidson-nathan/table.git@main#subdirectory=bindings/python"
```

Replace `main` with a release tag or commit for a reproducible install.
For Node.js 18 or newer, or a browser application, install the npm package.

```sh
npm install @nathansan/table
```

See the [browser guide](table-browser.md) for WebAssembly initialization
and file input.

## Conversion and ownership

Python and JavaScript pass byte sequences with explicit lengths.

### Bytes

Cell values and source identity use byte sequences:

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

Close tables and source trees when finished. A closed object cannot be used
again. Python also supports context managers.

A source tree exposes a table through `tree.table`. Keep the tree open while
using its table view. Returned byte values can be retained independently.

### Errors

Every non-OK status maps to a host exception carrying the status name, the
category name, the message, and any available position, record, field, limit,
widths, first occurrence, expected, or actual values. A status-only failure
still produces an exception with the status and category names.

Python raises `TableError` with `status`, `category`, `message`, and a `details`
dictionary. The JavaScript binding throws the runtime `TableError`, which extends
`Error`, preserves the original failure as `cause`, carries `status` and
`category` properties plus the available structured details, and exposes a
discriminated `details` array. The TypeScript declarations type that same class
and its detail union.

### Threading

Avoid using or closing the same native handle concurrently without external
synchronization. Each browser worker can initialize its own WebAssembly
module.

### Options and limits

Options include mode selection, header handling, and ragged-row policy.
All 14 limit fields are configurable. A zero limit selects the documented
finite default for that field. Unset fields keep their defaults.

## Supported platforms

The Python binding supports Linux and macOS. The JavaScript and TypeScript
package's published native addon targets Linux x64 with Node.js 18 or newer.
The
WebAssembly entry point supports modern browsers and web workers with
WebAssembly, BigInt, and ES modules. Node.js can also load it by supplying the
binary explicitly. See the [browser guide](table-browser.md).

The bindings provide buffer and lossless entry points. Native bindings also
provide synchronous file paths. For WebAssembly, read a browser `File` or fetch
a URL into a `Uint8Array` and call `parse`. The bindings do not expose the
`TableReader` callback API.

## Examples

The examples use `table-csv-1.0` and parse the shared input
[`docs/examples/input.csv`](examples/input.csv) with `header: present` and
print selected semantic values. Run them from the repository root with the corresponding package installed.

### Python

[View the Python example](examples/python/example.py).

Run from the repository root

```sh
make build-bindings-python
PYTHONPATH=build/python python3 -B docs/examples/python/example.py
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
make build-bindings-javascript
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

Use a TypeScript project with `@nathansan/table` installed. Compile the
example with your project's TypeScript settings and run the resulting
JavaScript with Node.js.

Expected stdout

```text
abi_version: 1.0
rows: 2n columns: 3n
column[2]: note
cell[0][2]: first, programmer
cell[1][2]: <empty>
canonical: "name,role,note\nAda Lovelace,engineer,\"first, programmer\"\nGrace Hopper,admiral,\n"
```

## Further reading

- [Python package guide](languages/python.md): installation and quick start.
- [JavaScript and TypeScript package guide](languages/javascript.md):
  JavaScript and TypeScript API.
- [API contract](table-api.md): AST-level `Table` and CST `SourceTree`
  contract.
