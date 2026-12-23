# Python binding

The Python package is a CPython extension over ABI version `1.0`. Build the C
shared library in `c/build`, then configure and build this package with
CMake. The extension includes only `c/include/table_abi.h` and links only
`table_abi`. Linux and macOS are supported.

`Table.parse(bytes)` and `Table.parse_file(path)` return semantic table
wrappers. `SourceTree.parse(bytes)` and `SourceTree.parse_file(path)` retain
original source identity and expose a table view. Options accept `Options` or a
dictionary. `Options` selects CSV/TSV/auto mode, header behavior, ragged-row
policy, and all fourteen finite limits. A zero limit preserves the ABI default.

Source and cell values use `bytes`; no UTF-8 conversion occurs implicitly.
`cell_text` and `column_text` decode explicitly and raise `UnicodeDecodeError`
for malformed data. Source spans are `(byte_offset, byte_length)` tuples, and
all sizes and offsets are Python integers.

Each wrapper owns its ABI handle, supports idempotent `close()` and context
management, and rejects access after closing. A `SourceTree.table` view keeps
its owner alive. Native errors raise `TableError` with `status`, `category`,
`message`, and a `details` dictionary containing available structured fields.
Independent parses may run concurrently. The GIL is released only during ABI
calls that do not access Python objects.
