# table

Read, validate, and write CSV and TSV files from C, C++, Rust, Go, Python,
or JavaScript/TypeScript. Cell values stay as text or bytes so you can choose
how to convert them.

## Quick start

Install the JavaScript package with npm.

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

For browsers and workers, use the [WebAssembly guide](docs/table-browser.md).

## Use table in your language

| Language | Getting started |
| --- | --- |
| JavaScript / TypeScript | [Install and use the npm package](bindings/javascript/README.md) |
| Python | [Install and parse CSV](docs/languages/python.md) |
| Go | [Install the Go module](docs/languages/go.md) |
| Rust | [Use the Cargo package](docs/languages/rust.md) |
| C | [C API quick start](docs/languages/c.md) |
| C++ | [C++ API quick start](docs/languages/cpp.md) |

C and C++ users can also follow the [native SDK installation guide](docs/table-native.md).

## Command line

Query CSV or TSV and write JSON, CSV, or TSV. With Go 1.22 or newer, install
the command from a repository checkout.

```sh
go install ./cmd/table
printf 'name,age\nAlice,30\nBob,20\n' | table --mode csv --compact '.[] | select(.age == "30")'
```

The command prints `{"name":"Alice","age":"30"}`. Ensure your Go binary
directory is on your `PATH`. See the [CLI guide](docs/table-cli.md) for queries
and options.

## Documentation

- [Runnable examples](docs/examples/README.md)
- [API reference](docs/table-api.md)
- [CSV and TSV format specification](docs/table-format-specification.md)
- [Documentation index](docs/README.md)
