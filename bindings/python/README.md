# table for Python

Parse and encode CSV and TSV from CPython using the table C library.

## Quick start

This example uses `table-csv-1.0` with a header row.

```python
import table

with table.Table.parse(b"name,role\nAda,engineer\n", table.Options(header=True)) as parsed:
    print(parsed.cell_text(0, 0))
```

Expected stdout

```text
Ada
```

## API overview

- `Table.parse` and `Table.parse_file` return semantic tables.
- `SourceTree.parse` and `SourceTree.parse_file` retain source bytes and expose
  a table through `tree.table`.
- `Options` configures the format, header, ragged rows, and resource limits.

Cell values and source identity are returned as `bytes`. Use `cell_text` or
`column_text` for explicit UTF-8 decoding. Native failures raise `TableError`
with status, category, and available diagnostic details.

Close tables and source trees with `close()` or a context manager. A table view
keeps its source tree alive.

## Build from source

From the repository root, build the C library first, then the Python extension.

```sh
make build-c
make build-c
make build-bindings-python
```

Building requires CPython development headers, a C compiler, and CMake.

Use the binding from the repository with the following environment setting.

```sh
export PYTHONPATH="$PWD/bindings/python${PYTHONPATH:+:$PYTHONPATH}"
```

See the [binding reference](../../docs/table-bindings.md) for options and errors.
