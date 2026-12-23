# table for C++

A C++17 library for parsing and encoding CSV and TSV. It provides semantic
tables, source-preserving trees, structured diagnostics, and resource limits.

## Build

With a C++17 compiler and CMake 3.16 or newer, run the following from the repository root.

```sh
make build-cpp
```

The public header is [table/table.hpp](include/table/table.hpp). Link against
the `table_cpp` CMake target when building from source.

## Usage

The `table` namespace provides `Parse`, `ParseReader`, and `ParseFile` for
semantic tables, along with lossless parsing variants for source trees.
Results carry either a value or a structured error.

See the [C++ example](../docs/examples/cpp/example.cpp) and its
[build instructions](../docs/examples/README.md). The
[format specification](../docs/table-format-specification.md) defines the
accepted syntax and canonical output.

## Tests

Run `make test-cpp` from the repository root.
