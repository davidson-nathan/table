# @nathansan/table

This package provides one JavaScript and TypeScript API over the version 1.0 C
ABI. It supports Node-API and includes only `c/include/table_abi.h`; the addon
links only the `table_abi` shared library. It does not contain parser or encoder
code.

The package contains a platform-specific Node-API addon and its `table_abi`
shared-library dependency. Build both from the repository root with
`make build-bindings-javascript`, or run `npm run build` from this directory.
The build requires a C compiler, CMake, Node.js headers, a TypeScript compiler
(`tsc`) on `PATH`, and the repository's C ABI source. The compiler is not
installed by this package. The first manual release, `@nathansan/table` 0.1.0,
supports Linux x64 only and declares `os: ["linux"]` and `cpu: ["x64"]`. Other
platforms require a separately built native addon and `table_abi` shared
library and are not part of this release. Node.js 18 or newer is required.

Run the package tests with `npm test` (or `make test-bindings-javascript` from
the repository root), the sanitizer suite with `npm run test:asan` (or
`make test-bindings-javascript-asan`), and create an archive with `npm pack`.
A package archive without both `lib/table_node.node` and the matching
`libtable_abi` shared library is unusable; `npm pack` rejects missing native
artifacts. Build and pack on Linux x64 for the first release, and do not
publish source-only archives or reuse native artifacts from a different
platform; other targets are not published.

## API

`abiVersion()` returns `"1.0"`. `Table.parse(bytes, options)` and
`Table.parseFile(path, options)` create semantic tables.
`SourceTree.parse(bytes, options)` and `SourceTree.parseFile(path, options)`
create lossless source trees. `SourceTree.table` returns its semantic table
view. Tables expose BigInt `rowCount` and `columnCount`, byte and explicitly
decoded text accessors, column lookup, `canonicalBytes()`, and `marshal()`.
Source trees expose copied `identityBytes()`, BOM state, source length, and
record, field, and cell spans.

Source and result bytes are `Uint8Array` values, allowing byte-exact input
transport. The parser rejects malformed UTF-8. Text accessors decode UTF-8
with fatal error handling. Access indexes may be nonnegative BigInts or safe
integer numbers. Count and length accessors return BigInts; the `*Number`
conveniences reject unsafe values. `defaultOptions()` returns the ABI defaults,
with all limit values represented as BigInts. User-provided options use
`mode: "csv" | "tsv" | "auto"`, `header: "absent" | "present"`,
`ragged: "error" | "pad-empty" | "truncate"`, and the camel-case `Limits`
fields. Limits accept BigInts or safe integer numbers.

Every native failure throws an `Error` with `status` and `category` properties,
and any available `position`, `record`, `field`, `limit`, width, first
occurrence, expected, and actual details. The runtime error is `TableError`,
which adds a discriminated `details` list and `TableError.from()`. `constants`
contains every ABI status, category, mode, header, and ragged value. The
declarations expose `Index`, `Limits`, `Options`, `Constants`, and
`DefaultOptions`; JavaScript and TypeScript import the same package root. There
is no reader callback or iterator API in this package.

## Ownership and concurrency

Every wrapper has an idempotent `close()` method, which is the primary release
path. Finalization only provides fallback cleanup. Operations on closed
wrappers throw. A table view retains its source-tree wrapper, and it becomes
unusable after that source tree is explicitly closed. Borrowed ABI data is
copied before it is returned. Calls are synchronous; native handles are not
thread-safe and the addon has no global mutable state.

The first release of the package supports Linux x64 only. Other platforms are
not part of this release and require a separately built native addon and
`table_abi` shared library. The addon must be compiled against the installed
Node headers. No package installation step is required.
