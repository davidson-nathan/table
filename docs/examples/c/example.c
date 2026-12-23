#include <stdio.h>

#include "table.h"

static void print_value(const char *label, const unsigned char *data,
                        size_t length) {
  printf("%s: ", label);
  if (length == 0) {
    fputs("<empty>", stdout);
  } else {
    fwrite(data, 1, length, stdout);
  }
  fputc('\n', stdout);
}

static void print_canonical(const unsigned char *data, size_t length) {
  fputs("canonical: \"", stdout);
  for (size_t index = 0; index < length; ++index) {
    unsigned char byte = data[index];
    switch (byte) {
      case '\\':
        fputs("\\\\", stdout);
        break;
      case '"':
        fputs("\\\"", stdout);
        break;
      case '\n':
        fputs("\\n", stdout);
        break;
      case '\r':
        fputs("\\r", stdout);
        break;
      case '\t':
        fputs("\\t", stdout);
        break;
      default:
        fputc(byte, stdout);
        break;
    }
  }
  fputs("\"\n", stdout);
}

int main(void) {
  TableOptions options = table_default_options();
  options.mode = TABLE_MODE_CSV;
  options.header = TABLE_HEADER_PRESENT;

  Table table;
  table_init(&table);
  TableError error;
  table_error_clear(&error);

  TableStatus status =
      table_parse_file("docs/examples/input.csv", &options, &table, &error);
  if (status != TABLE_STATUS_OK) {
    fprintf(stderr, "parse failed: %s\n", table_category_name(error.category));
    table_destroy(&table);
    return 1;
  }

  printf("header_count: %zu\n", table_column_count(&table));
  for (size_t column = 0; column < table_column_count(&table); ++column) {
    const TableString *name = NULL;
    if (!table_column_name(&table, column, &name)) {
      fputs("column lookup failed\n", stderr);
      table_destroy(&table);
      return 1;
    }
    char label[32];
    snprintf(label, sizeof label, "column[%zu]", column);
    print_value(label, name->data, name->length);
  }

  for (size_t row = 0; row < table_row_count(&table); ++row) {
    for (size_t column = 0; column < table_column_count(&table); ++column) {
      const TableString *cell = NULL;
      if (!table_cell(&table, row, column, &cell)) {
        fputs("cell lookup failed\n", stderr);
        table_destroy(&table);
        return 1;
      }
      char label[80];
      snprintf(label, sizeof label, "cell[%zu][%zu]", row, column);
      print_value(label, cell->data, cell->length);
    }
  }

  TableBytes canonical = {0};
  status = table_canonical_bytes(&table, &options.limits, &canonical, &error);
  if (status != TABLE_STATUS_OK) {
    fprintf(stderr, "encode failed: %s\n", table_category_name(error.category));
    table_destroy(&table);
    return 1;
  }
  print_canonical(canonical.data, canonical.length);

  table_bytes_destroy(&canonical);
  table_destroy(&table);
  return 0;
}
