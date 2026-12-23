# table for C

A C11 library for parsing and encoding CSV and TSV. The public API provides
semantic tables, source-preserving trees, structured diagnostics, and resource
limits.

## Build

With a C11 compiler and CMake 3.16 or newer, run the following from the repository root.

```sh
make build-c
```

The public headers are in [include/](include/). Use `table.h` for the native
API or `table_abi.h` for the shared library ABI.

## Usage

Initialize tables with `table_init` and source trees with
`table_source_tree_init` before parsing. Release them with `table_destroy` and
`table_source_tree_destroy`, respectively. String values carry explicit byte
lengths.

See the [C example](../docs/examples/c/example.c) and its
[build instructions](../docs/examples/README.md). The
[format specification](../docs/table-format-specification.md) defines the
accepted syntax and canonical output.

## Tests

Run `make test-c` from the repository root to build and run the C tests.
