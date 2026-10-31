#include "table.h"
#include "table_internal.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct MemoryReader {
  const unsigned char *data;
  size_t length;
  size_t cursor;
  size_t fail_at;
  bool fail_consume;
  size_t peeks;
} MemoryReader;

static int failures;

static void check(bool condition, const char *message) {
  if (!condition) {
    (void)fprintf(stderr, "C unit: %s\n", message);
    failures++;
  }
}

static bool bytes_are(const unsigned char *data, size_t length,
                      const unsigned char *expected, size_t expected_length) {
  return length == expected_length &&
         (length == 0U || memcmp(data, expected, length) == 0);
}

static TableStatus parse_with(const unsigned char *source, size_t length,
                              TableOptions options, Table *table,
                              TableError *error) {
  table_init(table);
  return table_parse(source, length, &options, table, error);
}

static TableStatus reader_peek(void *context, unsigned char *byte) {
  MemoryReader *reader = context;
  reader->peeks++;
  if (reader->cursor == reader->fail_at)
    return TABLE_STATUS_IO_FAILURE;
  if (reader->cursor == reader->length)
    return TABLE_STATUS_EOF;
  *byte = reader->data[reader->cursor];
  return TABLE_STATUS_OK;
}

static TableStatus reader_consume(void *context, size_t count) {
  MemoryReader *reader = context;
  if (reader->fail_consume || count > reader->length - reader->cursor) {
    return TABLE_STATUS_IO_FAILURE;
  }
  reader->cursor += count;
  return TABLE_STATUS_OK;
}

static void test_defaults_and_empty(void) {
  TableOptions options = table_default_options();
  Table table;
  TableError error;
  const unsigned char bom[] = {0xefU, 0xbbU, 0xbfU};
  check(options.mode == TABLE_MODE_CSV &&
            options.header == TABLE_HEADER_ABSENT &&
            options.ragged == TABLE_RAGGED_ERROR,
        "default options are concrete and strict");
  check(options.limits.max_input_bytes == INT64_C(16777216) &&
            options.limits.max_canonical_output_bytes == INT64_C(67108864),
        "finite defaults match the published values");
  options.header = TABLE_HEADER_PRESENT;
  check(parse_with(NULL, 0U, options, &table, &error) == TABLE_STATUS_OK &&
            !table.header_present && table.column_count == 0U &&
            table.row_count == 0U,
        "empty source does not create a header");
  table_destroy(&table);
  {
    TableSourceTree tree;
    TableBytes identity = {0};
    table_source_tree_init(&tree);
    check(table_parse_lossless(bom, sizeof(bom), &options, &tree, &error) ==
                  TABLE_STATUS_OK &&
              table_source_tree_has_bom(&tree) &&
              table_source_tree_length(&tree) == sizeof(bom) &&
              table_source_identity_copy(&tree, &identity) &&
              bytes_are(identity.data, identity.length, bom, sizeof(bom)),
          "BOM-only source is semantically empty and retained by identity");
    table_bytes_destroy(&identity);
    table_source_tree_destroy(&tree);
  }
}

static void test_parsing_and_encoding(void) {
  static const unsigned char csv[] = "name,value\nAlice,\"x,y\"\n";
  static const unsigned char expected_csv[] = "name,value\nAlice,\"x,y\"\n";
  static const unsigned char tsv[] = "a\t\"b\tc\"\n";
  static const unsigned char crlf[] = {0xefU, 0xbbU, 0xbfU, 'a', ',',  'b',
                                       '\r',  '\n',  '1',   ',', '"',  'x',
                                       '\r',  '\n',  'y',   '"', '\r', '\n'};
  TableOptions options = table_default_options();
  Table table;
  TableError error;
  TableBytes encoded = {0};
  const TableString *cell = NULL;
  options.header = TABLE_HEADER_PRESENT;
  check(parse_with(csv, sizeof(csv) - 1U, options, &table, &error) ==
            TABLE_STATUS_OK,
        "CSV header and quoted delimiter parse");
  check(
      table.header_present && table.column_count == 2U &&
          table.row_count == 1U && table.column_names_count == 2U &&
          table_column_index(&table, (const unsigned char *)"value", 5U,
                             NULL) &&
          table_cell(&table, 0U, 1U, &cell) &&
          bytes_are(cell->data, cell->length, (const unsigned char *)"x,y", 3U),
      "CSV semantic values remain strings and preserve order");
  check(table_canonical_bytes(&table, &options.limits, &encoded, &error) ==
                TABLE_STATUS_OK &&
            bytes_are(encoded.data, encoded.length, expected_csv,
                      sizeof(expected_csv) - 1U),
        "canonical CSV output is deterministic");
  table_bytes_destroy(&encoded);
  table_destroy(&table);

  options = table_default_options();
  options.mode = TABLE_MODE_TSV;
  check(parse_with(tsv, sizeof(tsv) - 1U, options, &table, &error) ==
                TABLE_STATUS_OK &&
            table.column_count == 2U && table.row_count == 1U &&
            table_cell(&table, 0U, 1U, &cell) &&
            bytes_are(cell->data, cell->length, (const unsigned char *)"b\tc",
                      3U),
        "quoted TSV horizontal tab is semantic data");
  table_destroy(&table);

  {
    TableSourceTree tree;
    TableSourceSpan record_span;
    TableSourceSpan field_span;
    TableSourceSpan cell_span;
    TableBytes identity = {0};
    unsigned char mutable_source[sizeof(crlf)];
    memcpy(mutable_source, crlf, sizeof(crlf));
    options = table_default_options();
    options.header = TABLE_HEADER_PRESENT;
    table_source_tree_init(&tree);
    check(table_parse_lossless(mutable_source, sizeof(mutable_source), &options,
                               &tree, &error) == TABLE_STATUS_OK &&
              table_source_tree_has_bom(&tree),
          "lossless parse retains source tree");
    check(table_cell(&tree.table, 0U, 1U, &cell) &&
              bytes_are(cell->data, cell->length, (const unsigned char *)"x\ny",
                        3U),
          "quoted CRLF decodes to one semantic LF");
    check(table_source_record_span(&tree, 0U, &record_span) &&
              record_span.byte_offset == 3U && record_span.byte_length == 5U &&
              table_source_field_span(&tree, 1U, 1U, &field_span) &&
              field_span.byte_offset == 10U && field_span.byte_length == 6U &&
              table_source_cell_span(&tree, 0U, 1U, &cell_span) &&
              cell_span.byte_offset == field_span.byte_offset &&
              cell_span.byte_length == field_span.byte_length,
          "source spans use original byte coordinates");
    mutable_source[3] = 'z';
    check(table_source_identity_copy(&tree, &identity) &&
              bytes_are(identity.data, identity.length, crlf, sizeof(crlf)),
          "source identity owns an immutable copy");
    check(table_canonical_bytes(&tree.table, &options.limits, &encoded,
                                &error) == TABLE_STATUS_OK &&
              encoded.length != sizeof(crlf) && encoded.data[0] != 0xefU,
          "canonical bytes are distinct from source identity");
    table_bytes_destroy(&identity);
    table_bytes_destroy(&encoded);
    table_source_tree_destroy(&tree);
  }
}

static void test_ragged_metadata(void) {
  static const unsigned char padded[] = "a,b\nx\n";
  static const unsigned char truncated[] = "a\nx,y\n";
  TableOptions options = table_default_options();
  TableSourceTree tree;
  TableBytes identity = {0};
  TableError error;
  const TableString *cell = NULL;
  TableSourceSpan span;
  options.header = TABLE_HEADER_PRESENT;
  options.ragged = TABLE_RAGGED_PAD_EMPTY;
  table_source_tree_init(&tree);
  check(table_parse_lossless(padded, sizeof(padded) - 1U, &options, &tree,
                             &error) == TABLE_STATUS_OK &&
            tree.table.synthesized_count == 1U &&
            tree.table.synthesized[0].row == 0U &&
            tree.table.synthesized[0].column == 1U &&
            table_cell(&tree.table, 0U, 1U, &cell) && cell->length == 0U &&
            !table_source_cell_span(&tree, 0U, 1U, &span),
        "padding creates empty semantic cells without source spans");
  table_source_tree_destroy(&tree);

  options.ragged = TABLE_RAGGED_TRUNCATE;
  table_source_tree_init(&tree);
  check(table_parse_lossless(truncated, sizeof(truncated) - 1U, &options, &tree,
                             &error) == TABLE_STATUS_OK &&
            tree.table.discarded_count == 1U &&
            tree.table.discarded[0].row == 0U &&
            tree.table.discarded[0].column == 1U &&
            tree.table.discarded[0].source_field == 1U &&
            table_source_identity_copy(&tree, &identity) &&
            bytes_are(identity.data, identity.length, truncated,
                      sizeof(truncated) - 1U),
        "truncation retains source field metadata");
  check(table_source_field_span(&tree, 1U, 1U, &span) &&
            span.byte_offset == 4U && span.byte_length == 1U &&
            !table_source_cell_span(&tree, 0U, 1U, &span),
        "discarded source fields remain addressable but not semantic cells");
  table_bytes_destroy(&identity);
  table_source_tree_destroy(&tree);
}

static void expect_error(const unsigned char *source, size_t length,
                         TableOptions options, TableCategory category,
                         uint64_t offset, uint64_t line, uint64_t column,
                         const char *message) {
  Table table;
  TableError error;
  TableStatus status = parse_with(source, length, options, &table, &error);
  check(status == TABLE_STATUS_ERROR && error.category == category &&
            error.has_position && error.position.byte_offset == offset &&
            error.position.line == line && error.position.column == column,
        message);
  table_destroy(&table);
}

static void test_diagnostics(void) {
  static const unsigned char invalid_utf8[] = {'a', ',', 0xffU};
  static const unsigned char bare_cr[] = {'a', ',', 'b', '\r', 'c'};
  static const unsigned char bare_cr_eof[] = {'t', 'a', 'i', 'l', '\r'};
  static const unsigned char invalid_quote[] = {'a', '"', 'b'};
  static const unsigned char unterminated[] = {'"', 'a'};
  static const unsigned char blank[] = {'\n'};
  static const unsigned char duplicate[] = {'a', ',', 'a'};
  static const unsigned char empty_header[] = {',', 'x'};
  static const unsigned char wrong_width[] = "a,b\n1\n";
  TableOptions options = table_default_options();
  Table table;
  TableError error;
  options.header = TABLE_HEADER_PRESENT;
  expect_error(invalid_utf8, sizeof(invalid_utf8), options,
               TABLE_CATEGORY_INVALID_UTF8, 2U, 1U, 3U,
               "invalid UTF-8 reports its first invalid source byte");
  options.header = TABLE_HEADER_ABSENT;
  expect_error(bare_cr, sizeof(bare_cr), options, TABLE_CATEGORY_INVALID_RECORD,
               3U, 1U, 4U, "bare CR reports invalid-record");
  check(parse_with(bare_cr_eof, sizeof(bare_cr_eof), options, &table,
                   &error) == TABLE_STATUS_ERROR &&
            error.category == TABLE_CATEGORY_INVALID_RECORD &&
            error.has_position && error.position.byte_offset == 4U &&
            error.position.byte_length == 1U && error.position.line == 1U &&
            error.position.column == 5U && error.has_record &&
            error.record == 0U && error.has_field && error.field == 0U,
        "bare CR at EOF reports the invalid source position");
  table_destroy(&table);
  expect_error(invalid_quote, sizeof(invalid_quote), options,
               TABLE_CATEGORY_INVALID_QUOTE, 1U, 1U, 2U,
               "quote inside an unquoted field reports invalid-quote");
  expect_error(unterminated, sizeof(unterminated), options,
               TABLE_CATEGORY_UNTERMINATED_QUOTED_FIELD, 2U, 1U, 3U,
               "unterminated quote reports EOF position");
  expect_error(blank, sizeof(blank), options, TABLE_CATEGORY_INVALID_RECORD, 0U,
               1U, 1U, "blank physical records are rejected");
  options.header = TABLE_HEADER_PRESENT;
  check(parse_with(duplicate, sizeof(duplicate), options, &table, &error) ==
                TABLE_STATUS_ERROR &&
            error.category == TABLE_CATEGORY_DUPLICATE_COLUMN &&
            error.position.byte_offset == 2U &&
            error.position.byte_length == 1U && error.has_first_occurrence &&
            error.first_occurrence.byte_offset == 0U,
        "duplicate columns identify both source occurrences");
  table_destroy(&table);
  check(parse_with(empty_header, sizeof(empty_header), options, &table,
                   &error) == TABLE_STATUS_ERROR &&
            error.category == TABLE_CATEGORY_INVALID_HEADER &&
            error.has_position && error.position.byte_length == 0U &&
            error.has_record && error.record == 0U && error.has_field &&
            error.field == 0U,
        "empty header names have a zero-length field position");
  table_destroy(&table);
  options.header = TABLE_HEADER_ABSENT;
  check(parse_with(wrong_width, sizeof(wrong_width) - 1U, options, &table,
                   &error) == TABLE_STATUS_ERROR &&
            error.category == TABLE_CATEGORY_INVALID_ROW_WIDTH &&
            error.position.byte_offset == 4U &&
            error.position.byte_length == 1U && error.expected_width == 2U &&
            error.actual_width == 1U && !error.has_field && error.record == 1U,
        "row-width diagnostics identify the offending record");
  table_destroy(&table);
}

static void expect_limit(const unsigned char *source, size_t length,
                         TableOptions options, const char *limit,
                         bool lossless) {
  TableError error;
  TableStatus status;
  if (lossless) {
    TableSourceTree tree;
    table_source_tree_init(&tree);
    status = table_parse_lossless(source, length, &options, &tree, &error);
    check(status == TABLE_STATUS_ERROR &&
              error.category == TABLE_CATEGORY_RESOURCE_LIMIT &&
              error.has_limit && strcmp(error.limit, limit) == 0,
          "lossless finite limit has its stable name");
    table_source_tree_destroy(&tree);
  } else {
    Table table;
    table_init(&table);
    status = table_parse(source, length, &options, &table, &error);
    check(status == TABLE_STATUS_ERROR &&
              error.category == TABLE_CATEGORY_RESOURCE_LIMIT &&
              error.has_limit && strcmp(error.limit, limit) == 0,
          "parse finite limit has its stable name");
    check(table.row_count == 0U && table.column_count == 0U,
          "failed parse publishes no partial table");
    table_destroy(&table);
  }
}

static void test_limits(void) {
  static const unsigned char two[] = "ab";
  static const unsigned char fields[] = "a,b";
  static const unsigned char records[] = "a\nb";
  static const unsigned char header[] = "ab";
  TableOptions options = table_default_options();
  options.limits.max_input_bytes = 1;
  expect_limit(two, sizeof(two) - 1U, options, "max_input_bytes", false);
  options = table_default_options();
  options.limits.max_records = 1;
  expect_limit(records, sizeof(records) - 1U, options, "max_records", false);
  options = table_default_options();
  options.limits.max_data_rows = 1;
  expect_limit(records, sizeof(records) - 1U, options, "max_data_rows", false);
  options = table_default_options();
  options.limits.max_fields_per_record = 1;
  expect_limit(fields, sizeof(fields) - 1U, options, "max_fields_per_record",
               false);
  options = table_default_options();
  options.limits.max_total_fields = 1;
  expect_limit(fields, sizeof(fields) - 1U, options, "max_total_fields", false);
  options = table_default_options();
  options.limits.max_columns = 1;
  expect_limit(fields, sizeof(fields) - 1U, options, "max_columns", false);
  options = table_default_options();
  options.header = TABLE_HEADER_PRESENT;
  options.limits.max_header_bytes = 1;
  expect_limit(header, sizeof(header) - 1U, options, "max_header_bytes", false);
  options = table_default_options();
  options.limits.max_cell_bytes = 1;
  expect_limit(two, sizeof(two) - 1U, options, "max_cell_bytes", false);
  options = table_default_options();
  options.limits.max_total_cell_bytes = 1;
  expect_limit(fields, sizeof(fields) - 1U, options, "max_total_cell_bytes",
               false);
  options = table_default_options();
  options.limits.max_retained_source_bytes = 1;
  expect_limit(records, sizeof(records) - 1U, options,
               "max_retained_source_bytes", true);
  options = table_default_options();
  options.limits.max_syntax_metadata_units = 1;
  expect_limit(two, 1U, options, "max_syntax_metadata_units", true);
  options = table_default_options();
  options.limits.max_diagnostic_bytes = 1;
  {
    static const unsigned char bad[] = {'"', 'x'};
    Table table;
    TableError error;
    check(parse_with(bad, sizeof(bad), options, &table, &error) ==
                  TABLE_STATUS_ERROR &&
              error.category == TABLE_CATEGORY_RESOURCE_LIMIT &&
              error.has_limit &&
              strcmp(error.limit, "max_diagnostic_bytes") == 0,
          "diagnostic budget replaces an oversized retained diagnostic");
    table_destroy(&table);
  }
  options = table_default_options();
  {
    Table table;
    TableError error;
    TableBytes output = {0};
    check(parse_with(two, 1U, options, &table, &error) == TABLE_STATUS_OK,
          "canonical output limit setup");
    options.limits.max_canonical_output_bytes = 1;
    check(table_canonical_bytes(&table, &options.limits, &output, &error) ==
                  TABLE_STATUS_ERROR &&
              error.category == TABLE_CATEGORY_RESOURCE_LIMIT &&
              strcmp(error.limit, "max_canonical_output_bytes") == 0 &&
              output.data == NULL && output.length == 0U,
          "canonical limit is checked before output allocation");
    table_destroy(&table);
  }
}

static void test_reader_and_api_validation(void) {
  static const unsigned char data[] = "abc";
  static const unsigned char crlf[] = {'a', '\r', '\n'};
  static const unsigned char row_width[] = "a\nb,c\nz";
  TableOptions options = table_default_options();
  Table table;
  TableError error;
  MemoryReader memory = {data, sizeof(data) - 1U, 0U, SIZE_MAX, false, 0U};
  TableReader reader = {&memory, reader_peek, reader_consume};
  table_init(&table);
  check(table_parse_reader(&reader, &options, &table, &error) ==
                TABLE_STATUS_OK &&
            table.row_count == 1U && table.column_count == 1U,
        "reader parses bounded bytes");
  table_destroy(&table);
  options.limits.max_input_bytes = 2;
  memory.cursor = 0U;
  memory.peeks = 0U;
  table_init(&table);
  check(table_parse_reader(&reader, &options, &table, &error) ==
                TABLE_STATUS_ERROR &&
            error.category == TABLE_CATEGORY_RESOURCE_LIMIT &&
            memory.cursor == 2U,
        "reader does not consume a byte beyond the input limit");
  table_destroy(&table);
  options = table_default_options();
  memory.cursor = 0U;
  memory.fail_at = 1U;
  check(table_parse_reader(&reader, &options, &table, &error) ==
                TABLE_STATUS_IO_FAILURE &&
            error.category == TABLE_CATEGORY_IO_FAILURE,
        "reader errors remain IO failures");
  memory.fail_at = SIZE_MAX;
  memory.fail_consume = true;
  check(table_parse_reader(&reader, &options, &table, &error) ==
                TABLE_STATUS_IO_FAILURE &&
            error.category == TABLE_CATEGORY_IO_FAILURE,
        "reader consume failures remain IO failures");
  memory.fail_consume = false;
  {
    MemoryReader crlf_memory = {crlf, sizeof(crlf), 0U, 2U, false, 0U};
    TableReader crlf_reader = {&crlf_memory, reader_peek, reader_consume};
    table_init(&table);
    check(table_parse_reader(&crlf_reader, &options, &table, &error) ==
                  TABLE_STATUS_IO_FAILURE &&
              error.category == TABLE_CATEGORY_IO_FAILURE,
          "reader failures during CRLF lookahead remain IO failures");
    table_destroy(&table);
  }
  {
    MemoryReader crlf_memory = {crlf, sizeof(crlf), 0U, SIZE_MAX, false, 0U};
    TableReader crlf_reader = {&crlf_memory, reader_peek, reader_consume};
    options.limits.max_input_bytes = 2;
    table_init(&table);
    check(table_parse_reader(&crlf_reader, &options, &table, &error) ==
                  TABLE_STATUS_ERROR &&
              error.category == TABLE_CATEGORY_RESOURCE_LIMIT &&
              error.has_limit && strcmp(error.limit, "max_input_bytes") == 0 &&
              crlf_memory.cursor == 2U,
          "CRLF lookahead stops at the input-byte limit");
    table_destroy(&table);
    options = table_default_options();
  }
  {
    MemoryReader width_memory = {
        row_width, sizeof(row_width) - 1U, 0U, 6U, false, 0U};
    TableReader width_reader = {&width_memory, reader_peek, reader_consume};
    table_init(&table);
    check(table_parse_reader(&width_reader, &options, &table, &error) ==
                  TABLE_STATUS_ERROR &&
              error.category == TABLE_CATEGORY_INVALID_ROW_WIDTH &&
              width_memory.cursor == 6U,
          "row width failure stops before reading the next source byte");
    table_destroy(&table);
  }
  options.mode = TABLE_MODE_AUTO;
  memory.peeks = 0U;
  check(table_parse_reader(&reader, &options, &table, &error) ==
                TABLE_STATUS_INVALID_ARGUMENT &&
            error.category == TABLE_CATEGORY_INVALID_MODE && memory.peeks == 0U,
        "reader rejects auto mode before reading");
  table_destroy(&table);
  check(table_parse_file("missing.unknown", &options, &table, &error) ==
                TABLE_STATUS_INVALID_ARGUMENT &&
            error.category == TABLE_CATEGORY_INVALID_MODE,
        "auto file mode rejects an unknown extension before opening it");
  table_destroy(&table);
}

static bool init_single_field_table(Table *table, bool header,
                                    const unsigned char *value,
                                    size_t length) {
  TableString *field;
  table_init(table);
  if (header) {
    table->columns = table_calloc(1U, sizeof(*table->columns));
    if (table->columns == NULL)
      return false;
    table->columns_capacity = 1U;
    table->column_names_count = 1U;
    table->column_count = 1U;
    table->header_present = true;
    field = &table->columns[0];
  } else {
    table->rows = table_calloc(1U, sizeof(*table->rows));
    if (table->rows == NULL)
      return false;
    table->rows_capacity = 1U;
    table->row_count = 1U;
    table->rows[0].cells = table_calloc(1U, sizeof(*table->rows[0].cells));
    if (table->rows[0].cells == NULL)
      return false;
    table->rows[0].count = 1U;
    table->column_count = 1U;
    field = &table->rows[0].cells[0];
  }
  field->data = table_alloc(length);
  if (field->data == NULL)
    return false;
  memcpy(field->data, value, length);
  field->length = length;
  return true;
}

static void check_encoder_category(const Table *table, TableCategory category) {
  TableOptions options = table_default_options();
  TableError error;
  TableBytes output = {0};
  TableStatus status =
      table_canonical_bytes(table, &options.limits, &output, &error);
  check(status == TABLE_STATUS_ERROR && error.category == category &&
            output.data == NULL && output.length == 0U,
        "canonical encoding reports the expected semantic category");
  table_bytes_destroy(&output);

  status = table_marshal(table, &options, &output, &error);
  check(status == TABLE_STATUS_ERROR && error.category == category &&
            output.data == NULL && output.length == 0U,
        "marshal reports the expected semantic category");
  table_bytes_destroy(&output);
}

static void test_encoder_control_categories(void) {
  static const struct {
    unsigned char value;
    bool header;
  } controls[] = {{0x00U, true}, {0x09U, false}, {0x0dU, true},
                  {0x1fU, false}, {0x7fU, false}};
  static const unsigned char invalid_utf8[] = {0xffU};
  size_t index;
  for (index = 0U; index < sizeof(controls) / sizeof(controls[0]); index++) {
    Table table;
    unsigned char value = controls[index].value;
    if (!init_single_field_table(&table, controls[index].header, &value,
                                 sizeof(value))) {
      check(false, "hand-built CSV table setup succeeds");
      table_destroy(&table);
      continue;
    }
    check_encoder_category(&table, TABLE_CATEGORY_INVALID_CONTROL);
    table_destroy(&table);
  }

  {
    Table table;
    if (!init_single_field_table(&table, false, invalid_utf8,
                                 sizeof(invalid_utf8))) {
      check(false, "malformed semantic value table setup succeeds");
      table_destroy(&table);
      return;
    }
    check_encoder_category(&table, TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION);
    table_destroy(&table);
  }
}

static void test_atomic_unmarshal_and_equality(void) {
  static const unsigned char good[] = "a,b";
  static const unsigned char bad[] = {'a', '\r'};
  TableOptions csv = table_default_options();
  TableOptions tsv = table_default_options();
  Table destination;
  TableError error;
  TableBytes output = {0};
  const TableString *cell;
  table_init(&destination);
  check(table_parse(good, sizeof(good) - 1U, &csv, &destination, &error) ==
            TABLE_STATUS_OK,
        "unmarshal destination setup");
  check(table_unmarshal(bad, sizeof(bad), &csv, &destination, &error) ==
                TABLE_STATUS_ERROR &&
            error.category == TABLE_CATEGORY_INVALID_RECORD &&
            table_row_count(&destination) == 1U &&
            table_cell(&destination, 0U, 1U, &cell) && cell->length == 1U &&
            memcmp(cell->data, "b", 1U) == 0,
        "failed unmarshal leaves its destination unchanged");
  tsv.mode = TABLE_MODE_TSV;
  {
    Table tsv_table;
    table_init(&tsv_table);
    check(table_parse(good, sizeof(good) - 1U, &tsv, &tsv_table, &error) ==
                  TABLE_STATUS_OK &&
              tsv_table.column_count == 1U,
          "TSV mode treats comma as ordinary field data");
    table_destroy(&tsv_table);
  }
  check(table_marshal(&destination, &tsv, &output, &error) ==
                TABLE_STATUS_INVALID_ARGUMENT &&
            error.category == TABLE_CATEGORY_INVALID_MODE,
        "marshal rejects a target mode mismatch");
  check(table_canonical_bytes(NULL, NULL, &output, &error) ==
                TABLE_STATUS_INVALID_ARGUMENT &&
            error.category == TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION,
        "canonical encoding rejects an unpublished table");
  table_destroy(&destination);
  table_bytes_destroy(&output);
}

static void allocation_failures_for_parse(const unsigned char *source,
                                          size_t length, TableOptions options,
                                          bool lossless) {
  size_t allocation_count;
  size_t index;
  table_test_alloc_disable();
  if (lossless) {
    TableSourceTree tree;
    TableError error;
    table_source_tree_init(&tree);
    check(table_parse_lossless(source, length, &options, &tree, &error) ==
              TABLE_STATUS_OK,
          "allocation injection lossless baseline");
    allocation_count = table_test_alloc_count();
    table_source_tree_destroy(&tree);
  } else {
    Table table;
    TableError error;
    table_init(&table);
    check(table_parse(source, length, &options, &table, &error) ==
              TABLE_STATUS_OK,
          "allocation injection AST baseline");
    allocation_count = table_test_alloc_count();
    table_destroy(&table);
  }
  for (index = 0U; index < allocation_count; index++) {
    TableStatus status;
    TableError error;
    table_test_alloc_fail_after(index);
    if (lossless) {
      TableSourceTree tree;
      table_source_tree_init(&tree);
      status = table_parse_lossless(source, length, &options, &tree, &error);
      table_test_alloc_disable();
      check(status == TABLE_STATUS_NO_MEMORY && tree.record_count == 0U &&
                tree.source == NULL && tree.table.row_count == 0U,
            "lossless allocation failure publishes nothing");
      table_source_tree_destroy(&tree);
    } else {
      Table table;
      table_init(&table);
      status = table_parse(source, length, &options, &table, &error);
      table_test_alloc_disable();
      check(status == TABLE_STATUS_NO_MEMORY && table.row_count == 0U &&
                table.column_count == 0U,
            "AST allocation failure publishes nothing");
      table_destroy(&table);
    }
  }
  table_test_alloc_disable();
}

static void allocation_failures_for_reader(const unsigned char *source,
                                           size_t length, TableOptions options,
                                           bool lossless) {
  size_t allocation_count;
  size_t index;
  table_test_alloc_disable();
  if (lossless) {
    MemoryReader memory = {source, length, 0U, SIZE_MAX, false, 0U};
    TableReader reader = {&memory, reader_peek, reader_consume};
    TableSourceTree tree;
    TableError error;
    table_source_tree_init(&tree);
    check(table_parse_reader_lossless(&reader, &options, &tree, &error) ==
              TABLE_STATUS_OK,
          "reader allocation injection lossless baseline");
    allocation_count = table_test_alloc_count();
    table_source_tree_destroy(&tree);
  } else {
    MemoryReader memory = {source, length, 0U, SIZE_MAX, false, 0U};
    TableReader reader = {&memory, reader_peek, reader_consume};
    Table table;
    TableError error;
    table_init(&table);
    check(table_parse_reader(&reader, &options, &table, &error) ==
              TABLE_STATUS_OK,
          "reader allocation injection AST baseline");
    allocation_count = table_test_alloc_count();
    table_destroy(&table);
  }
  for (index = 0U; index < allocation_count; index++) {
    TableStatus status;
    TableError error;
    table_test_alloc_fail_after(index);
    if (lossless) {
      MemoryReader memory = {source, length, 0U, SIZE_MAX, false, 0U};
      TableReader reader = {&memory, reader_peek, reader_consume};
      TableSourceTree tree;
      table_source_tree_init(&tree);
      status = table_parse_reader_lossless(&reader, &options, &tree, &error);
      table_test_alloc_disable();
      check(status == TABLE_STATUS_NO_MEMORY && tree.record_count == 0U &&
                tree.source == NULL && tree.table.row_count == 0U,
            "reader lossless allocation failure publishes nothing");
      table_source_tree_destroy(&tree);
    } else {
      MemoryReader memory = {source, length, 0U, SIZE_MAX, false, 0U};
      TableReader reader = {&memory, reader_peek, reader_consume};
      Table table;
      table_init(&table);
      status = table_parse_reader(&reader, &options, &table, &error);
      table_test_alloc_disable();
      check(status == TABLE_STATUS_NO_MEMORY && table.row_count == 0U &&
                table.column_count == 0U,
            "reader AST allocation failure publishes nothing");
      table_destroy(&table);
    }
  }
  table_test_alloc_disable();
}

static void test_allocation_failures(void) {
  static const unsigned char padded[] = "a,b\n\"x,\"\"y\"\n";
  static const unsigned char truncated[] = "a\n\"x,\"\"y\",z\n";
  static const unsigned char canonical_source[] = "a,b";
  TableOptions options = table_default_options();
  Table table;
  TableError error;
  TableBytes output = {0};
  size_t allocation_count;
  size_t index;
  static const unsigned char original[] = "old";
  options.header = TABLE_HEADER_PRESENT;
  options.ragged = TABLE_RAGGED_PAD_EMPTY;
  allocation_failures_for_parse(padded, sizeof(padded) - 1U, options, false);
  allocation_failures_for_parse(padded, sizeof(padded) - 1U, options, true);
  options.ragged = TABLE_RAGGED_TRUNCATE;
  allocation_failures_for_parse(truncated, sizeof(truncated) - 1U, options,
                                false);
  allocation_failures_for_parse(truncated, sizeof(truncated) - 1U, options,
                                true);
  allocation_failures_for_reader(truncated, sizeof(truncated) - 1U, options,
                                 false);
  allocation_failures_for_reader(truncated, sizeof(truncated) - 1U, options,
                                 true);
  options = table_default_options();
  table_test_alloc_disable();
  table_init(&table);
  check(table_parse(canonical_source, sizeof(canonical_source) - 1U, &options,
                    &table, &error) == TABLE_STATUS_OK,
        "atomic allocation injection source setup");
  allocation_count = table_test_alloc_count();
  table_destroy(&table);
  for (index = 0U; index < allocation_count; index++) {
    Table destination;
    const TableString *cell = NULL;
    TableStatus status;
    table_init(&destination);
    check(table_parse(original, sizeof(original) - 1U, &options, &destination,
                      &error) == TABLE_STATUS_OK,
          "atomic allocation injection destination setup");
    table_test_alloc_fail_after(index);
    status = table_unmarshal(canonical_source, sizeof(canonical_source) - 1U,
                             &options, &destination, &error);
    table_test_alloc_disable();
    check(status == TABLE_STATUS_NO_MEMORY && destination.row_count == 1U &&
              table_cell(&destination, 0U, 0U, &cell) && cell->length == 3U &&
              memcmp(cell->data, "old", 3U) == 0,
          "allocation failure leaves the unmarshal destination unchanged");
    table_destroy(&destination);
  }
  options = table_default_options();
  table_init(&table);
  check(table_parse(canonical_source, sizeof(canonical_source) - 1U, &options,
                    &table, &error) == TABLE_STATUS_OK,
        "canonical allocation injection setup");
  table_test_alloc_disable();
  check(table_canonical_bytes(&table, &options.limits, &output, &error) ==
            TABLE_STATUS_OK,
        "canonical allocation injection baseline");
  allocation_count = table_test_alloc_count();
  table_bytes_destroy(&output);
  for (index = 0U; index < allocation_count; index++) {
    TableStatus status;
    table_test_alloc_fail_after(index);
    status = table_canonical_bytes(&table, &options.limits, &output, &error);
    table_test_alloc_disable();
    check(status == TABLE_STATUS_NO_MEMORY && output.data == NULL &&
              output.length == 0U,
          "canonical allocation failure emits no prefix");
    table_bytes_destroy(&output);
  }
  {
    TableSourceTree tree;
    TableBytes identity = {0};
    table_source_tree_init(&tree);
    check(table_parse_lossless(canonical_source, sizeof(canonical_source) - 1U,
                               &options, &tree, &error) == TABLE_STATUS_OK,
          "identity allocation failure setup");
    table_test_alloc_fail_after(0U);
    check(!table_source_identity_copy(&tree, &identity) &&
              identity.data == NULL && identity.length == 0U &&
              tree.table.row_count == 1U,
          "identity allocation failure leaves its source tree unchanged");
    table_test_alloc_disable();
    table_source_tree_destroy(&tree);
  }
  table_destroy(&table);
  table_test_alloc_disable();
}

int main(void) {
  test_defaults_and_empty();
  test_parsing_and_encoding();
  test_ragged_metadata();
  test_diagnostics();
  test_limits();
  test_reader_and_api_validation();
  test_encoder_control_categories();
  test_atomic_unmarshal_and_equality();
  test_allocation_failures();
  table_test_alloc_disable();
  if (failures != 0) {
    (void)fprintf(stderr, "C unit: %d checks failed\n", failures);
    return 1;
  }
  (void)printf("C unit: all checks passed\n");
  return 0;
}
