# Table command-line tool

`table` queries CSV and TSV documents with a small jq-like query language and
writes JSON, CSV, or TSV. It is built from the Go implementation in this
repository and uses the public `table` package for all CSV and TSV parsing,
validation, limits, and canonical encoding.

The query language has its own reference:
[Table query language](table-cli-query.md). CSV and TSV grammar and format
behavior are defined by the
[format specification](table-format-specification.md).

## Contents

- [Build](#build)
- [Quick start](#quick-start)
- [Invocation](#invocation)
- [Options](#options)
- [Input modes](#input-modes)
- [Header policy](#header-policy)
- [Ragged rows](#ragged-rows)
- [Query views](#query-views)
- [Output formats](#output-formats)
- [Output header and columns](#output-header-and-columns)
- [Exit statuses](#exit-statuses)
- [Limits](#limits)
- [Security](#security)

## Build

From the repository root:

```sh
make build-cli
```

The binary is written to `build/bin/table`. The build does not install it, so
add `build/bin` to `PATH` or copy the binary to a directory on `PATH`. The
examples below assume the command is available as `table`.

Verify the build:

```sh
build/bin/table --version
```

Expected stdout

```text
table 1.0.0
```

## Quick start

Read CSV from standard input and keep the rows whose `age` cell is `30`:

```sh
printf 'name,age\nAlice,30\nBob,20\n' | table --mode csv --compact '.[] | select(.age == "30")'
```

Expected stdout

```text
{"name":"Alice","age":"30"}
```

With `data.csv`:

```text
name,age
Alice,30
Bob,20
```

the file extension selects the mode:

```sh
table --compact '.' data.csv
```

Expected stdout

```text
[{"name":"Alice","age":"30"},{"name":"Bob","age":"20"}]
```

Convert the same document to canonical CSV with an explicit header:

```sh
table --output csv '.' data.csv
```

Expected stdout

```text
name,age
Alice,30
Bob,20
```

## Invocation

```text
table [options] QUERY [FILE]
```

| Argument | Meaning |
|---|---|
| `QUERY` | One query argument. Required unless `--null-input` is set, which defaults it to `.`. Quote the query in the shell. |
| `FILE` | Optional input path. Omitted or `-` reads standard input. At most one file is accepted. |

Options must come before `QUERY`; parsing stops at the first positional
argument. Use `--` to end option parsing when a query or path begins with `-`.
With `--null-input`, the query is evaluated once against `null` and no file or
standard input is read.

## Options

| Option | Values | Default | Meaning |
|---|---|---|---|
| `-m`, `--mode` | `auto`, `csv`, `tsv` | `auto` | Input format. `auto` requires a file extension. |
| `--header` | `present`, `absent` | `present` | Whether the first input record is a header. |
| `--output-header` | `auto`, `present`, `absent` | `auto` | Header policy for CSV and TSV output. |
| `--ragged` | `error`, `pad`, `truncate` | `error` | Row-width policy for input and generated table rows. |
| `--view` | `rows`, `table` | `rows` | Shape of the query input. |
| `-o`, `--output` | `json`, `csv`, `tsv`, `auto` | `json` | Output encoding. `auto` uses the effective input mode. |
| `--column NAME` | repeatable | none | Output column name and order for CSV and TSV output. |
| `-c`, `--compact` | flag | off | Compact JSON output. JSON only. |
| `-r`, `--raw-output` | flag | off | Write string results without JSON quotes. JSON only. |
| `-S`, `--sort-keys` | flag | off | Sort JSON object keys during serialization. JSON only. |
| `-n`, `--null-input` | flag | off | Evaluate the query once with `null` input. |
| `--limit N` | positive integer | query work default | Override the query work limit. Omitting the option uses the default; an explicit `0` is rejected. |
| `--version` | flag | off | Print the version and exit. |
| `-h`, `--help` | flag | off | Print usage and exit. |

Enum values are validated, enum options and `--limit` may be given only once,
and a negative, zero, or malformed `--limit` is a usage error. `--compact`,
`--raw-output`, and `--sort-keys` are rejected with CSV or TSV output instead
of being ignored. `--column` and `--output-header` values other than `auto`
are rejected with JSON output.

```sh
table --null-input --limit 0 --compact '.'
```

Exit status `2`, stderr

```text
table: usage: invalid value "0" for flag -limit: limit must be greater than zero
```

## Input modes

| Situation | `--mode auto` behavior |
|---|---|
| File path ending in `.csv` or `.tsv` | Selects CSV or TSV. The extension is matched case-insensitively. |
| File path with another extension | Error before the file is opened. |
| Standard input (no `FILE`, or `FILE` is `-`) | Error. Streams have no filename. |
| `--null-input` | Error. A concrete mode is still required. |

Use `--mode csv` or `--mode tsv` for standard input and null input. An explicit
mode also overrides a mismatched or unrecognized file extension. Content is
never sniffed to choose between CSV and TSV.

Standard input under the default auto mode is an input error:

```sh
printf 'a,b\n' | table '.'
```

Exit status `3`, stderr

```text
table: mode: mode auto requires a file extension; use --mode csv or --mode tsv
```

## Header policy

`--header` is an explicit semantic choice; there is no header sniffing.

| Policy | Behavior |
|---|---|
| `present` (default) | The first record is the header. Its names must be unique and nonempty. In the rows view, each data row becomes an object keyed by those names. Column order is retained for output. |
| `absent` | Every record is a data row. In the rows view, each row becomes an array of string cells. No column names are invented; use numeric indexes or explicit `--column` names for output. The first data row sets the expected width. |

An empty input document produces an empty rows array, not a synthetic header
row.

## Ragged rows

`--ragged` selects how rows whose width differs from the expected width are
handled. The expected width is the header width when a header is present and
the first data row width otherwise.

| Policy | Short row | Long row |
|---|---|---|
| `error` (default) | Error | Error |
| `pad` | Padded with empty cells | Error |
| `truncate` | Error | Extra cells dropped |

The same policy applies to row arrays converted to native table output.

```sh
printf 'a,b,c\n1,2\n' | table --mode csv --ragged pad --compact '.'
```

Expected stdout

```text
[{"a":"1","b":"2","c":""}]
```

## Query views

`--view` controls the value the query receives.

**Rows view** (`--view rows`, default)

| Input | Query input |
|---|---|
| Header present | Array of objects, one per data row, in row order. Keys follow column order. |
| Header absent | Array of arrays, one per data row, in row order. |

**Table view** (`--view table`) exposes one envelope object. The shape below is
schematic JSON, not a runnable example:

```json
{
  "header": true,
  "columns": ["name", "age"],
  "rows": [{"name": "Alice", "age": "30"}]
}
```

The envelope is a query representation, not a new file format. `header` and
`columns` are metadata used when a result is converted back to CSV or TSV.
`columns` is an empty array for headerless input.

```sh
table --view table --compact '.' data.csv
```

Expected stdout

```text
{"header":true,"columns":["name","age"],"rows":[{"name":"Alice","age":"30"},{"name":"Bob","age":"20"}]}
```

## Output formats

### JSON

JSON is the default output. Each result is serialized independently, in
generator order, followed by one newline.

| Option | Effect |
|---|---|
| none | Indented JSON with two-space indentation. |
| `--compact` | Removes optional indentation and inter-value whitespace. Values are unchanged. |
| `--raw-output` | Writes string results as their UTF-8 bytes plus a newline. Non-string results remain JSON values. |
| `--sort-keys` | Sorts object keys during serialization. It does not change table column metadata. |

A query with zero results writes no stdout and exits successfully. Output is
buffered and checked against a 64 MiB JSON output limit before anything is
written, so a parse, evaluation, conversion, or encoding failure never leaves a
partial result on stdout.

### CSV and TSV

`--output csv` and `--output tsv` encode exactly one query result as a table.
`--output auto` selects CSV or TSV from the effective input mode. Output is
independent of input, so CSV to TSV and TSV to CSV conversion are allowed.
The bytes come from the library's canonical encoder, including its quoting,
line endings, UTF-8 validation, and limits.

```sh
printf 'name\tage\nAlice\t30\n' | table --mode tsv --output csv '.'
```

Expected stdout

```text
name,age
Alice,30
```

The single result must be one of:

1. An array of row arrays whose cells are strings.
2. An array of row objects with a determinable ordered column list.
3. A table envelope with `header`, `columns`, and `rows` fields.

Scalars, a single row object, mixed row arrays and objects, nested non-cell
values, multiple top-level results, and rows without determinable columns are
conversion errors. Wrap a single row object in an array, for example `[.]`.
Non-string cells are never stringified implicitly; use `tostring` in the query.

```sh
table --mode tsv --output auto '.' data.tsv
```

Expected stdout (the separators are literal tab characters)

```text
name	age
Alice	30
```

## Output header and columns

`--output-header` and `--column` apply to CSV and TSV output only.

- With header-present source metadata, unchanged row objects use the source
  columns in source order.
- Repeated `--column NAME` flags define the output order and may select a
  subset of object fields.
- Fields created by the query need explicit `--column` names when no source
  schema contains them.
- Duplicate column names are errors. Missing object fields are errors, not
  empty cells. A `null` cell is not an empty cell.
- Row arrays are positional. Their width must be consistent under the selected
  `--ragged` policy.
- `--output-header auto` preserves a source or envelope header for object
  rows. Row arrays are headerless. An empty result keeps the source header.
- `--output-header present` emits a header and requires names from `--column`
  or source metadata. For row arrays the name count must equal the width.
- `--output-header absent` suppresses the header but still uses explicit
  columns to select object fields.
- A table envelope must have a boolean `header`, a string array `columns`, and
  an array `rows`. With `header: true`, columns must be unique and nonempty and
  rows must be objects. With `header: false`, rows must be arrays and columns
  must be empty unless `--column` replaces them.
- `--output-header` may override an envelope's header state, but it cannot
  invent column names.

Explicit columns for headerless input:

```sh
printf 'Alice,30\nBob,20\n' | table --mode csv --header absent --output csv --output-header present --column name --column age '.'
```

Expected stdout

```text
name,age
Alice,30
Bob,20
```

Selecting one column from header-present input:

```sh
table --output csv --column name '.' data.csv
```

Expected stdout

```text
name
Alice
Bob
```

## Exit statuses

| Status | Category |
|---:|---|
| `0` | Success, including a query with zero results. |
| `2` | Usage or option error. |
| `3` | Input, file, mode, UTF-8, or table parse error. |
| `4` | Query parse error. |
| `5` | Query evaluation or resource-limit error. |
| `6` | Query conversion error, or native result shape, column, or cell-type conversion error. |
| `7` | Output encoding, write, or output-limit error. |
| `8` | Internal invariant error. |

Failures write one diagnostic to stderr, prefixed with `table:`. Query
diagnostics include a byte offset, line, and column when a position is
available, including evaluation errors tied to an expression. Input errors
include the file path when a named file was read. Diagnostics never go to
stdout, and results are buffered and validated before writing.

A malformed query:

```sh
table --mode csv --compact '.[' data.csv
```

Exit status `4`, stderr

```text
table: query: invalid path step at byte 2 (line 1, column 3)
```

## Limits

Query limits are finite and shared across the whole evaluation. A pipe or
builtin cannot reset a budget.

| Limit | Default |
|---|---:|
| Query bytes | 1 MiB (`1048576`) |
| AST nodes | `4096` |
| Query and evaluation depth | `128` |
| Generated results | `4194304` |
| Work units | `10000000` |
| String bytes | 64 MiB (`67108864`) |

`--limit N` overrides the work limit only. `N` must be a positive integer and
may be given once. Omitting it uses the default work limit; an explicit `0` is
a usage error.

The default result budget covers ordinary pipelines over a maximum-size table
(1,000,000 data rows). A query that generates very many results can still
exceed it; the run then exits `5` with a limit error. Each result also charges
one work unit, so the work limit can bind first.

```sh
table --null-input --mode csv --limit 1 --compact '[1,2,3] | .[]'
```

Exit status `5`, stderr

```text
table: limit: work limit exceeded at byte 0 (line 1, column 1)
```

Input and output also use the table library's finite defaults, including 16 MiB
of input (`16777216`), 1,000,000 data rows, 16,384 columns, 1 MiB per cell,
64 MiB of total cell bytes, and 64 MiB of canonical output. The
[API contract](table-api.md) lists every limit and its stable key; the
[format specification](table-format-specification.md) defines their format
behavior.

## Security

The command treats input files, standard input, query text, and table cells as
untrusted data.

- Query text is never evaluated as Go, shell, or template code.
- There are no imports, modules, environment expansion, network access, or
  process execution.
- Input paths are opened only when supplied explicitly. No output file is
  written; stdout and stderr are the only output channels.
- CSV formula-like strings remain ordinary strings and are never executed or
  rewritten.
- The library enforces UTF-8, quoting, control-character, and row limits.
- Query, traversal, result, string, and output limits are finite.
- Diagnostics are bounded and do not echo unbounded source data, query text,
  cell contents, environment values, credentials, or module paths.
- Output is validated and length-checked before it is written.
