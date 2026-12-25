# @nathansan/table

Parse and encode CSV and TSV in JavaScript or TypeScript. The package
includes TypeScript declarations.

## Requirements

- Node.js 18 or newer
- Linux x64

## Installation

```sh
npm install @nathansan/table
```

## Quick start

This example uses `table-csv-1.0` with a header row.

```js
const { Table } = require('@nathansan/table');

const table = Table.parse(Buffer.from('name,role\nAda,engineer\n'), {
  mode: 'csv',
  header: 'present',
});

try {
  console.log(table.cellText(0, 0));
} finally {
  table.close();
}
```

Expected stdout

```text
Ada
```

## API overview

- `Table.parse(bytes, options)` and `Table.parseFile(path, options)` return a
  semantic table.
- `SourceTree.parse(bytes, options)` and `SourceTree.parseFile(path, options)`
  retain the original bytes and expose a table through `tree.table`.
- Tables provide cell and column access, `canonicalBytes()`, and `marshal()`.
- Options configure the format, header, ragged rows, and resource limits.
  `defaultOptions()` returns the defaults.

Input and output use `Uint8Array`. Text accessors decode UTF-8 explicitly.
Counts and offsets use `bigint`; indexes also accept safe integer numbers.
Parsing and encoding failures throw `TableError` with a status, category, and
available diagnostic details.

Call `close()` when finished with a table or source tree. A source tree's table
view becomes unusable when the tree is closed.

## Building from source

For a local build, run the following from the repository root. You need
CMake, a C compiler, Node.js headers, and `tsc` on your PATH.

```sh
make build-bindings-javascript
```

Import the local package from `bindings/javascript` after building. See the
[binding reference](../../docs/table-bindings.md) for options and errors.

## License

[Apache-2.0](LICENSE)
