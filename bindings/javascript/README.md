# @nathansan/table

Parse and encode CSV and TSV in JavaScript or TypeScript. The package includes
TypeScript declarations, a native Node.js binding, and a WebAssembly entry
point for browsers and workers.

## Install

```sh
npm install @nathansan/table
```

## Node.js quick start

```js
const { Table } = require('@nathansan/table');

const table = Table.parse(Buffer.from('name,role\nAda,engineer\n'), {
  mode: 'csv',
  header: 'present',
});

try {
  console.log(table.cellText(0, 0)); // Ada
} finally {
  table.close();
}
```

Node.js 18 or newer is required. The published native binary targets Linux
x64. On other platforms, use the [WebAssembly entry point](#nodejs-with-webassembly)
or build the native binding from source.

## Read and write data

Use `Table.parseFile(path, options)` to read a local file in Node.js. To encode
a table, call `canonicalBytes()` for the table's format or
`marshal({ mode: 'csv' })` for a CSV table. Both return a `Uint8Array`.

- `cellText(row, column)` returns a UTF-8 string or `undefined`.
  Use `cellBytes` for raw bytes.
- `columnIndex(name)` finds a column by header name.
- `SourceTree.parse(bytes, options)` retains the original input and exposes
  the parsed table through `tree.table`.
- `TableError` includes a status, category, and available diagnostic details.

Options include `mode` (`csv`, `tsv`, or `auto`), `header` (`present` or
`absent`), ragged-row handling, and resource limits. Counts and offsets are
`bigint`; indexes also accept safe integer numbers.

Close tables and source trees when finished. A source tree's table view is
valid only while the tree is open.

## Browsers and workers

Initialize WebAssembly once before parsing. This example uses a bundler that
supports `new URL(..., import.meta.url)`, such as Vite.

```ts
import { initTableWasm, Table } from '@nathansan/table/wasm';

await initTableWasm();

const bytes = new TextEncoder().encode('name,role\nAda,engineer\n');
const table = Table.parse(bytes, { mode: 'csv', header: 'present' });
try {
  console.log(table.cellText(0, 0)); // Ada
} finally {
  table.close();
}
```

For a browser `File`, use `new Uint8Array(await file.arrayBuffer())` as the
input. Initialize WebAssembly separately in each worker. The portable entry
point does not support `parseFile`.

If you serve the WebAssembly asset at a custom URL, set its location on the
first initialization.

```ts
await initTableWasm({ locateFile: (name) => '/assets/' + name });
```

### Node.js with WebAssembly

For Node.js runtimes that cannot fetch local file URLs, supply the binary
explicitly in an ES module.

```ts
import { readFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { initTableWasm, Table } from '@nathansan/table/wasm';

const require = createRequire(import.meta.url);
await initTableWasm({
  wasmBinary: await readFile(require.resolve('@nathansan/table/table.wasm')),
});

const table = Table.parse(Buffer.from('name\nAda\n'), { header: 'present' });
try {
  console.log(table.cellText(0, 0)); // Ada
} finally {
  table.close();
}
```

## Further reading

- [Binding reference](https://github.com/davidson-nathan/table/blob/main/docs/table-bindings.md) for options, errors, and resource ownership
- [Browser and worker guide](https://github.com/davidson-nathan/table/blob/main/docs/table-browser.md) for file input and asset loading
- [Project documentation](https://github.com/davidson-nathan/table/blob/main/docs/README.md)

## License

[Apache-2.0](LICENSE)
