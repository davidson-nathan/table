# table for C

Parse and encode CSV and TSV with the C11 API.

## Quick start

Build from the repository root with CMake 3.16 or newer and a C11 compiler.

```sh
make build-c
```

Include `table.h` from `c/include/` and link the `table_c` library.

```c
#include <stdio.h>
#include "table.h"

int main(void) {
    const unsigned char input[] = "name,role\nAda,engineer\n";
    TableOptions options = table_default_options();
    options.mode = TABLE_MODE_CSV;
    options.header = TABLE_HEADER_PRESENT;
    Table table;
    TableError error;
    table_init(&table);
    table_error_clear(&error);

    TableStatus status = table_parse(input, sizeof input - 1, &options, &table, &error);
    if (status == TABLE_STATUS_OK) {
        const TableString *name = NULL;
        if (table_cell(&table, 0, 0, &name)) {
            fwrite(name->data, 1, name->length, stdout);
            putchar('\n');
        }
    } else {
        fprintf(stderr, "parse failed: %s\n", table_category_name(error.category));
    }
    table_destroy(&table);
    return status == TABLE_STATUS_OK ? 0 : 1;
}
```

## Common operations

- Use `table_parse_file` or `table_parse_reader` for files or streams.
- Use `table_canonical_bytes` to encode a table and release the output with `table_bytes_destroy`.
- Use the lossless parsing functions with `TableSourceTree` to retain source bytes and spans.

Strings returned by table lookups are borrowed until the table is destroyed or
replaced. See the [API reference](../docs/table-api.md) and
[runnable examples](../docs/examples/README.md).
