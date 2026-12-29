# @nathansan/table

Parse and encode CSV and TSV in JavaScript or TypeScript. The package
includes TypeScript declarations. The package provides a Node.js native binding
and a portable WebAssembly binding for browsers and workers. Both use the same C
implementation.

## Installation

```sh
npm install @nathansan/table
```

## Browser and worker quick start

Use the explicit WebAssembly entry point with a bundler that supports
`new URL(..., import.meta.url)`, such as Vite. Await initialization once before
calling the synchronous API.

```ts
import { initTableWasm, Table } from '@nathansan/table/wasm';

await initTableWasm();
const table = Table.parse(new TextEncoder().encode('name,role\nAda,engineer\n'), {
  mode: 'csv',
  header: 'present',
});
try {
  console.log(table.cellText(0, 0)); // Ada
} finally {
  table.close();
}
```

Browser-aware bundlers also select WebAssembly for `@nathansan/table`.
The explicit `/wasm` entry works independently of the bundler's export
conditions. In TypeScript, use `moduleResolution: "bundler"` or `"node16"`
with a compatible module setting. Serve the generated `.wasm` file alongside
the generated `table_wasm.mjs`, or supply a URL override.

```ts
await initTableWasm({
  locateFile: (name) => '/assets/' + name,
});
```

Browsers have no synchronous filesystem paths. Read a `File` with
`new Uint8Array(await file.arrayBuffer())`, or fetch a URL and pass the
response bytes to `Table.parse` or `SourceTree.parse`. The portable
`parseFile` methods throw with guidance. For runtimes that cannot fetch
local file URLs, pass the binary explicitly. For example, in Node.js ESM:

```ts
import { readFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { initTableWasm } from '@nathansan/table/wasm';
const require = createRequire(import.meta.url);
await initTableWasm({
  wasmBinary: await readFile(require.resolve('@nathansan/table/table.wasm')),
});
```

Initialization is shared across calls. If loading fails, a later call can retry.

## Node.js quick start

The default Node.js entry uses the native addon and requires Node.js 18 or
newer. The published native binary targets Linux x64. On other platforms use
`/wasm` with the binary supplied as above, or build the native binding locally.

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

The portable artifacts are included in the repository and npm package.
To rebuild them after changing the C core or bridge, install Emscripten
(tested with 3.1.69) and run from `bindings/javascript`.

```sh
npm run build:wasm
npm run test:wasm
```

The build uses the C sources directly and does not require the Node addon.
To smoke-test a browser and module worker, serve this directory over HTTP and
open `test/browser.html`.

Import the local package from `bindings/javascript` after building. See the
[binding reference](../../docs/table-bindings.md) for options and errors.

## License

[Apache-2.0](LICENSE)
