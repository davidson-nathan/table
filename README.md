# table

Parse and write CSV and TSV with a consistent API across languages.

Use `table` to read rows and columns, validate input, or preserve the original
source for inspection. Cell values remain strings so you can choose how to
convert them.

## Quick start

Install the JavaScript/TypeScript package on Linux x64 with Node.js 18 or newer.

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

## Choose your language

| Language | Getting started |
| --- | --- |
| C | [C guide](c/README.md) |
| C++ | [C++ guide](cpp/README.md) |
| Rust | [Rust guide](rust/README.md) |
| Go | [Go guide](go/README.md) |
| Python | [Python guide](bindings/python/README.md) |
| JavaScript / TypeScript | [Package guide](bindings/javascript/README.md) |

## Command line

Query CSV or TSV and output JSON, CSV, or TSV.

```sh
make build-cli
printf 'name,age\nAlice,30\nBob,20\n' | build/bin/table --mode csv --compact '.[] | select(.age == "30")'
```

The command prints `{"name":"Alice","age":"30"}`.
See the [CLI guide](docs/table-cli.md) for options and query examples.

## Learn more

- [Runnable examples](docs/examples/README.md)
- [API reference](docs/table-api.md)
- [CSV and TSV format specification](docs/table-format-specification.md)
- [Documentation index](docs/README.md)