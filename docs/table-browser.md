# JavaScript and TypeScript in the browser

The `@nathansan/table/wasm` entry point runs the C parser and encoder as
WebAssembly. It works in modern browsers and web workers with ES modules,
WebAssembly, and BigInt support. No Node.js addon is loaded in the browser.

## Install and initialize

Install the package in your application.

```sh
npm install @nathansan/table
```

Import the WebAssembly entry point and await initialization once. After it
finishes, parsing and encoding are synchronous.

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

The same code works in JavaScript. Use a bundler that supports
`new URL(..., import.meta.url)` for WebAssembly assets. Browser-aware bundlers
can also resolve the package root to the portable entry point. The explicit
`/wasm` import works without relying on that condition. For TypeScript, use
`moduleResolution: "bundler"` or `"node16"` with a compatible module setting.

## Read a file selected by the user

Browsers provide files through the File API. Pass the bytes to `Table.parse`.

```ts
import { initTableWasm, Table } from '@nathansan/table/wasm';

await initTableWasm();

async function readCsv(file: File): Promise<string | undefined> {
  const bytes = new Uint8Array(await file.arrayBuffer());
  const table = Table.parse(bytes, { mode: 'csv', header: 'present' });
  try {
    return table.cellText(0, 0);
  } finally {
    table.close();
  }
}
```

For a URL, check the HTTP response before reading its body.

```ts
const response = await fetch('/data.csv');
if (!response.ok) throw new Error(`HTTP ${response.status}`);
const bytes = new Uint8Array(await response.arrayBuffer());
const table = Table.parse(bytes, { header: 'present' });
try {
  console.log(table.rowCount);
} finally {
  table.close();
}
```

Use `SourceTree.parse` with the same bytes when you need original source bytes
or spans. Close the tree when finished. Its borrowed table view becomes
unusable when the tree closes. The portable `parseFile` methods throw because
browser paths cannot be read synchronously.

## Serve the WebAssembly asset

The generated JavaScript loads `table_wasm.wasm` relative to its module.
Ensure your deployment includes the asset. If you serve it at another URL,
configure the location on the first initialization.

```ts
await initTableWasm({
  locateFile: (name) => '/assets/' + name,
});
```

Serve the file over HTTP with the `application/wasm` content type. If loading
fails, fix the asset URL or server response and retry initialization. Concurrent
initialization calls share the same promise.

## Run the repository example

From the repository root, start a local HTTP server.

```sh
make build-bindings-javascript
python3 -m http.server 8000
```

Open [the browser example](http://localhost:8000/docs/examples/browser/).
The [example source](examples/browser/index.html) imports the built
WebAssembly binding from `build/bindings/javascript`. It displays a sample table
and accepts a CSV file.

For a module worker, import the same `/wasm` entry point and call
`initTableWasm()` inside the worker before parsing. Each worker initializes
its own module. Send bytes or plain results between the worker and the page.

See the [binding guide](table-bindings.md) for options, errors, and ownership.
The [package guide](languages/javascript.md) also covers Node.js usage.
