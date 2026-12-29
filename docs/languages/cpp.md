# table for C++

Parse and encode CSV and TSV with C++17.

## Quick start

Install the native SDK for your platform. See the [native installation guide](../table-native.md).

Include `table/table.hpp` and link the `table_cpp` library.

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

See the [API reference](../table-api.md) and
[runnable examples](../examples/README.md).
