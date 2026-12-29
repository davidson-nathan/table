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

## Install

Use CPython 3.10 or newer and a C compiler. Pip builds the bundled C library
into the extension, so no separate CMake build or shared library is required.

From the repository root

```sh
python -m pip install ./bindings/python
```

From Git, pinned to a tag or commit containing the Python packaging files

```sh
python -m pip install "git+https://github.com/davidson-nathan/table.git@main#subdirectory=bindings/python"
```

See the [Python and JavaScript binding guide](../../docs/table-bindings.md)
for options and errors.
