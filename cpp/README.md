# table for C++

Parse and encode CSV and TSV with the independent C++17 implementation.

## Quick start

Build from the repository root with CMake 3.16 or newer and a C++17 compiler.

```sh
make build-cpp
```

Include `table/table.hpp` from `cpp/include/` and link the `table_cpp` library.

```cpp
#include <iostream>
#include <table/table.hpp>

int main() {
    table::Options options;
    options.mode = table::Mode::Csv;
    options.header = table::HeaderMode::Present;

    auto parsed = table::Parse("name,role\nAda,engineer\n", options);
    if (!parsed) {
        std::cerr << table::category_name(parsed.error().category) << '\n';
        return 1;
    }
    auto cell = parsed.value()->cell(0, 0);
    if (cell && cell.value() && cell.value()->has_value()) {
        std::cout << cell.value()->value() << '\n';
    }
}
```

## Common operations

- Use `ParseFile` or `ParseReader` for files or streams.
- Use `canonical_bytes` to encode a table.
- Use the lossless parsing variants to retain source bytes and spans.

See the [API reference](../docs/table-api.md) and
[runnable examples](../docs/examples/README.md).
