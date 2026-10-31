# Table C implementation

The independent C11 library is in `include/table.h` and `src/`. It owns CSV
and TSV parsing, the semantic `Table`, lossless `TableSourceTree`, canonical
encoding, stable diagnostics, and finite resource limits. It has no dependency
on the C++, Rust, or Go implementations and does not expose the future C ABI.

Initialize each destination with `table_init` or
`table_source_tree_init` before parsing. Destroy initialized values with
`table_destroy` or `table_source_tree_destroy`. Byte and reader operations
require a concrete mode. File operations accept `TABLE_MODE_AUTO`, resolved
from a case-insensitive `.csv` or `.tsv` suffix. `TableReader.peek` returns
`TABLE_STATUS_OK`, `TABLE_STATUS_EOF`, or `TABLE_STATUS_IO_FAILURE`; the
matching `consume` callback advances bytes only after a successful peek.
All returned semantic strings and source identities are owned by the table
value or returned allocation and use explicit byte lengths.

Build and test only the C implementation from the repository root:

```text
make build-c
make test-c
make test-spec-c
```

The CMake project also supports direct invocation:

```text
cmake -S c -B c/build -DCMAKE_BUILD_TYPE=Debug
cmake --build c/build
ctest --test-dir c/build --output-on-failure
```

Specification fixture pairing is owned by `tests/spec/`. Bounded deterministic
lexer, parser, and marshal seed replayers are owned by `fuzz/` and consume the
committed roots under `../tests/fixtures/fuzz/`.
