# table

Parse and write CSV and TSV with a consistent API across languages.

Use `table` to read rows and columns, validate input, or preserve the original
source for inspection. Cell values remain strings so you can choose how to
convert them.

## Getting started

### Python

Requires CPython 3.10 or newer and a C compiler. Install from Git with

```sh
python -m pip install "git+https://github.com/davidson-nathan/table.git@main#subdirectory=bindings/python"
```

Pin `main` to a release tag or commit for reproducible installs. See the
[Python guide](docs/languages/python.md) for local installation and usage.

### JavaScript / TypeScript

Use the native binding on Node.js 18 or newer, or WebAssembly in browsers
and web workers. Both share the same C implementation.

```sh
npm install @nathansan/table
```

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

For browsers and web workers, initialize WebAssembly once before parsing:

```ts
import { initTableWasm, Table } from '@nathansan/table/wasm';

await initTableWasm();
const table = Table.parse(new TextEncoder().encode('name,role\nAda,engineer\n'), {
  header: 'present',
});
try {
  console.log(table.cellText(0, 0)); // Ada
} finally {
  table.close();
}
```

See the [browser guide](docs/table-browser.md) for file uploads, asset loading,
and a runnable example. The [package guide](docs/languages/javascript.md)
covers Node.js platform requirements and the full API overview.

### Go

Requires Go 1.22 or newer. Install the module in your Go project with

```sh
go get github.com/davidson-nathan/table/go
```

To update an existing dependency, run
`go get github.com/davidson-nathan/table/go@latest`. See the [Go guide](docs/languages/go.md)
for more examples and API guidance.

```go
package main

import (
    "fmt"
    "log"

    "github.com/davidson-nathan/table/go"
)

func main() {
    options := table.DefaultOptions()
    options.Mode = table.ModeCsv
    options.Header = table.HeaderPresent

    parsed, err := table.Parse([]byte("name,role\nAda,engineer\n"), options)
    if err != nil {
        log.Fatal(err)
    }
    if name, ok := parsed.Cell(0, 0); ok {
        fmt.Println(name) // Ada
    }
}
```

## Choose your language

| Language | Getting started |
| --- | --- |
| C | [C guide](docs/languages/c.md) |
| C++ | [C++ guide](docs/languages/cpp.md) |
| Rust | [Rust guide](docs/languages/rust.md) |
| Go | [Go guide](docs/languages/go.md) |
| Python | [Python guide](docs/languages/python.md) |
| JavaScript / TypeScript | [Package guide](docs/languages/javascript.md) |

## Command line

Query CSV or TSV and output JSON, CSV, or TSV.

```sh
make build-cli
printf 'name,age\nAlice,30\nBob,20\n' | build/bin/table --mode csv --compact '.[] | select(.age == "30")'
```

The command prints `{"name":"Alice","age":"30"}`.
See the [CLI guide](docs/table-cli.md) for options and query examples.

## Building from source

Run `make build` for the native implementations, `make build-bindings` for the
Python and JavaScript bindings, and `make test` for the language test suites.
Generated project artifacts are written under `build/`. The built Python package
is available with `PYTHONPATH=build/python` and the npm package can be packed
from `build/bindings/javascript` after building the bindings.

## Learn more

- [Runnable examples](docs/examples/README.md)
- [API reference](docs/table-api.md)
- [CSV and TSV format specification](docs/table-format-specification.md)
- [Documentation index](docs/README.md)
