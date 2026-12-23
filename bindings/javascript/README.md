# @nathansan/table

Parse and encode CSV and TSV in JavaScript or TypeScript with the same API.
The package uses the table C ABI and includes TypeScript declarations.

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

Expected output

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

From the repository root, run `make build-bindings-javascript` to build the
native addon and TypeScript output. This requires CMake, a C compiler, Node.js
headers, and `tsc` on your PATH. Run `npm test` from this directory to build
and test the package.

## License

[Apache-2.0](LICENSE)
