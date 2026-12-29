#include "table_internal.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Buffer {
  unsigned char *data;
  size_t length;
  size_t capacity;
} Buffer;

typedef struct ParsedField {
  TableString value;
  TableSourceSpan span;
  TablePosition position;
  bool quoted;
} ParsedField;

typedef struct Parser {
  const unsigned char *source;
  size_t length;
  size_t cursor;
  uint64_t line;
  uint64_t column;
  TableOptions options;
  Table *table;
  TableSourceTree *tree;
  const TableReader *reader;
  unsigned char *reader_data;
  size_t reader_capacity;
  bool reader_eof;
  bool allocation_failure;
  TableError error;
  TableCategory failure_category;
  const char *failure_limit;
  Buffer field_value;
  ParsedField *fields;
  size_t fields_count;
  size_t fields_capacity;
  size_t record_start;
  TablePosition record_position;
  size_t record_first_field;
  size_t field_start;
  TablePosition field_position;
  bool field_quoted;
  size_t quote_start;
  uint64_t records_committed;
  uint64_t total_fields_committed;
  uint64_t total_cell_bytes;
  uint64_t metadata_units;
  uint64_t header_bytes;
  bool header_bytes_precharged;
  uint64_t row_width;
  bool has_row_width;
  size_t record_end;
} Parser;

static const char *const limit_names[] = {"max_input_bytes",
                                          "max_records",
                                          "max_data_rows",
                                          "max_fields_per_record",
                                          "max_total_fields",
                                          "max_columns",
                                          "max_header_bytes",
                                          "max_cell_bytes",
                                          "max_total_cell_bytes",
                                          "max_retained_source_bytes",
                                          "max_syntax_metadata_units",
                                          "max_diagnostics",
                                          "max_diagnostic_bytes",
                                          "max_canonical_output_bytes"};

TableLimits table_default_limits(void) {
  TableLimits limits = {INT64_C(16777216), INT64_C(1000000),  INT64_C(1000000),
                        INT64_C(16384),    INT64_C(16777216), INT64_C(16384),
                        INT64_C(1048576),  INT64_C(1048576),  INT64_C(67108864),
                        INT64_C(16777216), INT64_C(16777216), INT64_C(1),
                        INT64_C(65536),    INT64_C(67108864)};
  return limits;
}

TableOptions table_default_options(void) {
  TableOptions options;
  options.mode = TABLE_MODE_CSV;
  options.header = TABLE_HEADER_ABSENT;
  options.ragged = TABLE_RAGGED_ERROR;
  options.limits = table_default_limits();
  return options;
}

const char *table_category_name(TableCategory category) {
  static const char *const names[] = {"",
                                      "invalid-utf8",
                                      "invalid-mode",
                                      "unexpected-token",
                                      "invalid-quote",
                                      "unterminated-quoted-field",
                                      "invalid-control",
                                      "invalid-record",
                                      "invalid-header",
                                      "duplicate-column",
                                      "invalid-row-width",
                                      "resource-limit",
                                      "unsupported-representation",
                                      "io-failure",
                                      "output-failure"};
  if ((unsigned int)category >=
      (unsigned int)(sizeof(names) / sizeof(names[0]))) {
    return "";
  }
  return names[(size_t)category];
}

const char *table_mode_name(TableMode mode) {
  switch (mode) {
  case TABLE_MODE_CSV:
    return "csv";
  case TABLE_MODE_TSV:
    return "tsv";
  case TABLE_MODE_AUTO:
    return "auto";
  default:
    return NULL;
  }
}

const char *table_ragged_name(TableRaggedPolicy policy) {
  switch (policy) {
  case TABLE_RAGGED_ERROR:
    return "error";
  case TABLE_RAGGED_PAD_EMPTY:
    return "pad-empty";
  case TABLE_RAGGED_TRUNCATE:
    return "truncate";
  default:
    return NULL;
  }
}

void table_error_clear(TableError *error) {
  if (error != NULL) {
    memset(error, 0, sizeof(*error));
  }
}

void table_init(Table *table) {
  if (table != NULL) {
    memset(table, 0, sizeof(*table));
    table->_initialized = TABLE_MAGIC;
    table->mode = TABLE_MODE_CSV;
    table->ragged = TABLE_RAGGED_ERROR;
  }
}

static void string_destroy(TableString *string) {
  if (string != NULL) {
    table_dealloc(string->data);
    string->data = NULL;
    string->length = 0U;
  }
}

void table_destroy(Table *table) {
  size_t index;
  if (table == NULL || table->_initialized != TABLE_MAGIC) {
    return;
  }
  for (index = 0U; index < table->column_names_count; index++) {
    string_destroy(&table->columns[index]);
  }
  table_dealloc(table->columns);
  for (index = 0U; index < table->row_count; index++) {
    size_t column;
    for (column = 0U; column < table->rows[index].count; column++) {
      string_destroy(&table->rows[index].cells[column]);
    }
    table_dealloc(table->rows[index].cells);
  }
  table_dealloc(table->rows);
  table_dealloc(table->synthesized);
  table_dealloc(table->discarded);
  memset(table, 0, sizeof(*table));
}

void table_source_tree_init(TableSourceTree *tree) {
  if (tree != NULL) {
    memset(tree, 0, sizeof(*tree));
    tree->_initialized = TABLE_TREE_MAGIC;
    table_init(&tree->table);
  }
}

void table_source_tree_destroy(TableSourceTree *tree) {
  if (tree == NULL || tree->_initialized != TABLE_TREE_MAGIC) {
    return;
  }
  table_destroy(&tree->table);
  table_dealloc(tree->source);
  table_dealloc(tree->records);
  table_dealloc(tree->fields);
  table_dealloc(tree->quotes);
  table_dealloc(tree->doubled_quotes);
  table_dealloc(tree->line_endings);
  memset(tree, 0, sizeof(*tree));
}

static bool table_is_valid(const Table *table) {
  return table != NULL && table->_initialized == TABLE_MAGIC &&
         (table->mode == TABLE_MODE_CSV || table->mode == TABLE_MODE_TSV) &&
         table_ragged_name(table->ragged) != NULL;
}

size_t table_column_count(const Table *table) {
  return table_is_valid(table) ? table->column_count : 0U;
}

size_t table_row_count(const Table *table) {
  return table_is_valid(table) ? table->row_count : 0U;
}

bool table_cell(const Table *table, size_t row, size_t column,
                const TableString **cell) {
  if (!table_is_valid(table) || row >= table->row_count ||
      column >= table->rows[row].count || cell == NULL) {
    return false;
  }
  *cell = &table->rows[row].cells[column];
  return true;
}

bool table_column_name(const Table *table, size_t column,
                       const TableString **name) {
  if (!table_is_valid(table) || !table->header_present ||
      column >= table->column_names_count || name == NULL) {
    return false;
  }
  *name = &table->columns[column];
  return true;
}

static bool string_equal(const TableString *left, const TableString *right) {
  return left->length == right->length &&
         (left->length == 0U ||
          memcmp(left->data, right->data, left->length) == 0);
}

bool table_column_index(const Table *table, const unsigned char *name,
                        size_t length, size_t *column) {
  size_t index;
  if (!table_is_valid(table) || !table->header_present ||
      (length != 0U && name == NULL)) {
    return false;
  }
  for (index = 0U; index < table->column_names_count; index++) {
    const TableString *candidate = &table->columns[index];
    if (candidate->length == length &&
        (length == 0U || memcmp(candidate->data, name, length) == 0)) {
      if (column != NULL) {
        *column = index;
      }
      return true;
    }
  }
  return false;
}

bool table_equal_content(const Table *left, const Table *right) {
  size_t row;
  if (!table_is_valid(left) || !table_is_valid(right) ||
      left->header_present != right->header_present ||
      left->column_names_count != right->column_names_count ||
      left->column_count != right->column_count ||
      left->row_count != right->row_count) {
    return false;
  }
  for (row = 0U; row < left->column_names_count; row++) {
    if (!string_equal(&left->columns[row], &right->columns[row])) {
      return false;
    }
  }
  for (row = 0U; row < left->row_count; row++) {
    size_t column;
    if (left->rows[row].count != right->rows[row].count) {
      return false;
    }
    for (column = 0U; column < left->rows[row].count; column++) {
      if (!string_equal(&left->rows[row].cells[column],
                        &right->rows[row].cells[column])) {
        return false;
      }
    }
  }
  return true;
}

bool table_equal_format(const Table *left, const Table *right) {
  return table_equal_content(left, right) && left->mode == right->mode;
}

bool table_equal_policy(const Table *left, const Table *right) {
  size_t index;
  if (!table_equal_content(left, right) || left->ragged != right->ragged ||
      left->synthesized_count != right->synthesized_count ||
      left->discarded_count != right->discarded_count) {
    return false;
  }
  for (index = 0U; index < left->synthesized_count; index++) {
    if (left->synthesized[index].row != right->synthesized[index].row ||
        left->synthesized[index].column != right->synthesized[index].column) {
      return false;
    }
  }
  for (index = 0U; index < left->discarded_count; index++) {
    if (left->discarded[index].row != right->discarded[index].row ||
        left->discarded[index].column != right->discarded[index].column ||
        left->discarded[index].source_field !=
            right->discarded[index].source_field) {
      return false;
    }
  }
  return true;
}

bool table_equal_full(const Table *left, const Table *right) {
  return table_equal_format(left, right) && table_equal_policy(left, right);
}

static void parser_free_fields(Parser *parser) {
  size_t index;
  for (index = 0U; index < parser->fields_count; index++) {
    string_destroy(&parser->fields[index].value);
  }
  table_dealloc(parser->fields);
  parser->fields = NULL;
  parser->fields_count = 0U;
  parser->fields_capacity = 0U;
  table_dealloc(parser->field_value.data);
  memset(&parser->field_value, 0, sizeof(parser->field_value));
}

static void parser_fail(Parser *parser, TableCategory category,
                        const char *limit, const TablePosition *position,
                        bool has_record, uint64_t record, bool has_field,
                        uint64_t field) {
  parser->failure_category = category;
  parser->failure_limit = limit;
  table_error_clear(&parser->error);
  parser->error.category = category;
  if (position != NULL) {
    parser->error.has_position = true;
    parser->error.position = *position;
  }
  parser->error.has_record = has_record;
  parser->error.record = record;
  parser->error.has_field = has_field;
  parser->error.field = field;
  if (limit != NULL) {
    parser->error.has_limit = true;
    parser->error.limit = limit;
  }
}

static void parser_resource(Parser *parser, const char *limit) {
  parser_fail(parser, TABLE_CATEGORY_RESOURCE_LIMIT, limit, NULL, false, 0U,
              false, 0U);
}

static bool parser_charge_metadata(Parser *parser, uint64_t units) {
  uint64_t maximum = (uint64_t)parser->options.limits.max_syntax_metadata_units;
  if (parser->tree == NULL) {
    return true;
  }
  if (units > UINT64_MAX - parser->metadata_units ||
      parser->metadata_units + units > maximum) {
    parser_resource(parser, limit_names[10]);
    return false;
  }
  parser->metadata_units += units;
  return true;
}

static bool parser_charge_header_bytes(Parser *parser, size_t amount) {
  uint64_t next;
  if (!parser->options.header || parser->records_committed != 0U) {
    return true;
  }
  if ((uint64_t)amount > UINT64_MAX - parser->header_bytes) {
    parser_resource(parser, limit_names[6]);
    return false;
  }
  next = parser->header_bytes + (uint64_t)amount;
  if (next > (uint64_t)parser->options.limits.max_header_bytes) {
    parser_resource(parser, limit_names[6]);
    return false;
  }
  parser->header_bytes = next;
  return true;
}

static bool reserve_array(void **array, size_t *capacity, size_t needed,
                          size_t item_size) {
  size_t next_capacity;
  size_t bytes;
  void *grown;
  if (needed <= *capacity) {
    return true;
  }
  next_capacity = *capacity == 0U ? 4U : *capacity;
  while (next_capacity < needed) {
    if (next_capacity > SIZE_MAX / 2U) {
      next_capacity = needed;
      break;
    }
    next_capacity *= 2U;
  }
  if (!table_size_mul(next_capacity, item_size, &bytes)) {
    return false;
  }
  grown = table_realloc(*array, bytes);
  if (grown == NULL) {
    return false;
  }
  *array = grown;
  *capacity = next_capacity;
  return true;
}

static bool tree_push_record(TableSourceTree *tree, TableSourceRecord record) {
  if (tree->record_count == SIZE_MAX) {
    return false;
  }
  if (!reserve_array((void **)&tree->records, &tree->records_capacity,
                     tree->record_count + 1U, sizeof(*tree->records))) {
    return false;
  }
  tree->records[tree->record_count++] = record;
  return true;
}

static bool tree_push_field(TableSourceTree *tree, TableSourceField field) {
  if (tree->field_count == SIZE_MAX ||
      !reserve_array((void **)&tree->fields, &tree->fields_capacity,
                     tree->field_count + 1U, sizeof(*tree->fields))) {
    return false;
  }
  tree->fields[tree->field_count++] = field;
  return true;
}

static bool tree_push_quote(TableQuoteSpan **array, size_t *count,
                            size_t *capacity, TableQuoteSpan span) {
  if (*count == SIZE_MAX ||
      !reserve_array((void **)array, capacity, *count + 1U, sizeof(**array))) {
    return false;
  }
  (*array)[(*count)++] = span;
  return true;
}

static bool tree_push_line_ending(TableSourceTree *tree,
                                  TableLineEnding ending) {
  if (tree->line_ending_count == SIZE_MAX ||
      !reserve_array((void **)&tree->line_endings, &tree->line_endings_capacity,
                     tree->line_ending_count + 1U,
                     sizeof(*tree->line_endings))) {
    return false;
  }
  tree->line_endings[tree->line_ending_count++] = ending;
  return true;
}

static bool parser_append_field_byte(Parser *parser, const unsigned char *data,
                                     size_t length, size_t source_width) {
  size_t required;
  size_t next_capacity;
  size_t cell_budget;
  uint64_t next_total;
  void *grown;
  if ((uint64_t)length > UINT64_MAX - (uint64_t)parser->field_value.length ||
      (uint64_t)parser->field_value.length + (uint64_t)length >
          (uint64_t)parser->options.limits.max_cell_bytes) {
    parser_resource(parser, limit_names[7]);
    return false;
  }
  if ((uint64_t)length > UINT64_MAX - parser->total_cell_bytes) {
    parser_resource(parser, limit_names[8]);
    return false;
  }
  next_total = parser->total_cell_bytes + (uint64_t)length;
  if (next_total > (uint64_t)parser->options.limits.max_total_cell_bytes) {
    parser_resource(parser, limit_names[8]);
    return false;
  }
  if (!table_size_add(parser->field_value.length, length, &required)) {
    return false;
  }
  if (!parser_charge_header_bytes(parser, source_width)) {
    return false;
  }
  parser->header_bytes_precharged = true;
  if (required > parser->field_value.capacity) {
    next_capacity =
        parser->field_value.capacity == 0U ? 16U : parser->field_value.capacity;
    while (next_capacity < required) {
      if (next_capacity > SIZE_MAX / 2U) {
        next_capacity = required;
        break;
      }
      next_capacity *= 2U;
    }
    cell_budget =
        (uint64_t)parser->options.limits.max_cell_bytes > (uint64_t)SIZE_MAX
            ? SIZE_MAX
            : (size_t)parser->options.limits.max_cell_bytes;
    if (next_capacity > cell_budget)
      next_capacity = cell_budget;
    if (next_capacity < required)
      return false;
    grown = table_realloc(parser->field_value.data, next_capacity);
    if (grown == NULL) {
      return false;
    }
    parser->field_value.data = grown;
    parser->field_value.capacity = next_capacity;
  }
  if (length != 0U) {
    memcpy(parser->field_value.data + parser->field_value.length, data, length);
  }
  parser->field_value.length = required;
  parser->total_cell_bytes = next_total;
  return true;
}

static bool parser_utf8(const Parser *parser, size_t offset, uint32_t *scalar,
                        size_t *width) {
  const unsigned char *s = parser->source;
  size_t remaining = parser->length - offset;
  unsigned char a = s[offset];
  if (a <= 0x7fU) {
    *scalar = a;
    *width = 1U;
    return true;
  }
  if (a >= 0xc2U && a <= 0xdfU) {
    if (remaining < 2U || s[offset + 1U] < 0x80U || s[offset + 1U] > 0xbfU) {
      return false;
    }
    *scalar =
        ((uint32_t)(a & 0x1fU) << 6U) | (uint32_t)(s[offset + 1U] & 0x3fU);
    *width = 2U;
    return true;
  }
  if (a >= 0xe0U && a <= 0xefU) {
    unsigned char b;
    unsigned char c;
    if (remaining < 3U) {
      return false;
    }
    b = s[offset + 1U];
    c = s[offset + 2U];
    if (c < 0x80U || c > 0xbfU || (a == 0xe0U && (b < 0xa0U || b > 0xbfU)) ||
        (a == 0xedU && (b < 0x80U || b > 0x9fU)) ||
        ((a != 0xe0U && a != 0xedU) && (b < 0x80U || b > 0xbfU))) {
      return false;
    }
    *scalar = ((uint32_t)(a & 0x0fU) << 12U) | ((uint32_t)(b & 0x3fU) << 6U) |
              (uint32_t)(c & 0x3fU);
    *width = 3U;
    return true;
  }
  if (a >= 0xf0U && a <= 0xf4U) {
    unsigned char b;
    unsigned char c;
    unsigned char d;
    if (remaining < 4U) {
      return false;
    }
    b = s[offset + 1U];
    c = s[offset + 2U];
    d = s[offset + 3U];
    if (c < 0x80U || c > 0xbfU || d < 0x80U || d > 0xbfU ||
        (a == 0xf0U && (b < 0x90U || b > 0xbfU)) ||
        (a == 0xf4U && (b < 0x80U || b > 0x8fU)) ||
        ((a != 0xf0U && a != 0xf4U) && (b < 0x80U || b > 0xbfU))) {
      return false;
    }
    *scalar = ((uint32_t)(a & 0x07U) << 18U) | ((uint32_t)(b & 0x3fU) << 12U) |
              ((uint32_t)(c & 0x3fU) << 6U) | (uint32_t)(d & 0x3fU);
    *width = 4U;
    return true;
  }
  return false;
}

static size_t bounded_size(int64_t limit) {
  return (uint64_t)limit > (uint64_t)SIZE_MAX ? SIZE_MAX : (size_t)limit;
}

static bool parser_ensure_end(Parser *parser, size_t end) {
  if (parser->reader == NULL) {
    if (end > parser->length)
      return false;
    if ((uint64_t)end > (uint64_t)parser->options.limits.max_input_bytes) {
      parser_resource(parser, limit_names[0]);
      return false;
    }
    if (parser->tree != NULL &&
        (uint64_t)end >
            (uint64_t)parser->options.limits.max_retained_source_bytes) {
      parser_resource(parser, limit_names[9]);
      return false;
    }
    return true;
  }
  if (end <= parser->length)
    return true;
  while (parser->length < end && !parser->reader_eof) {
    unsigned char byte;
    TableStatus status = parser->reader->peek(parser->reader->context, &byte);
    size_t input_limit;
    size_t retained_limit;
    size_t allocation_limit;
    size_t required;
    size_t capacity;
    void *grown;
    if (status == TABLE_STATUS_EOF) {
      parser->reader_eof = true;
      break;
    }
    if (status != TABLE_STATUS_OK) {
      parser_fail(parser, TABLE_CATEGORY_IO_FAILURE, NULL, NULL, false, 0U,
                  false, 0U);
      return false;
    }
    input_limit = bounded_size(parser->options.limits.max_input_bytes);
    retained_limit =
        parser->tree == NULL
            ? SIZE_MAX
            : bounded_size(parser->options.limits.max_retained_source_bytes);
    if ((uint64_t)parser->length >=
        (uint64_t)parser->options.limits.max_input_bytes) {
      parser_resource(parser, limit_names[0]);
      return false;
    }
    if (parser->tree != NULL &&
        (uint64_t)parser->length >=
            (uint64_t)parser->options.limits.max_retained_source_bytes) {
      parser_resource(parser, limit_names[9]);
      return false;
    }
    if (!table_size_add(parser->length, 1U, &required)) {
      parser->allocation_failure = true;
      return false;
    }
    allocation_limit =
        input_limit < retained_limit ? input_limit : retained_limit;
    if (required > parser->reader_capacity) {
      capacity = parser->reader_capacity == 0U ? 64U : parser->reader_capacity;
      if (capacity > SIZE_MAX / 2U)
        capacity = SIZE_MAX;
      else
        capacity *= 2U;
      if (capacity > allocation_limit)
        capacity = allocation_limit;
      if (capacity < required) {
        parser->allocation_failure = true;
        return false;
      }
      grown = table_realloc(parser->reader_data, capacity);
      if (grown == NULL) {
        parser->allocation_failure = true;
        return false;
      }
      parser->reader_data = grown;
      parser->reader_capacity = capacity;
      parser->source = parser->reader_data;
    }
    if (parser->reader->consume(parser->reader->context, 1U) !=
        TABLE_STATUS_OK) {
      parser_fail(parser, TABLE_CATEGORY_IO_FAILURE, NULL, NULL, false, 0U,
                  false, 0U);
      return false;
    }
    parser->reader_data[parser->length] = byte;
    parser->length = required;
  }
  return end <= parser->length;
}

static bool parser_prepare_scalar(Parser *parser) {
  size_t end;
  size_t width = 1U;
  unsigned char first;
  if (!table_size_add(parser->cursor, 1U, &end))
    return false;
  if (!parser_ensure_end(parser, end)) {
    return parser->failure_category == TABLE_CATEGORY_NONE &&
           !parser->allocation_failure;
  }
  first = parser->source[parser->cursor];
  if (first >= 0xc2U && first <= 0xdfU)
    width = 2U;
  else if (first >= 0xe0U && first <= 0xefU)
    width = 3U;
  else if (first >= 0xf0U && first <= 0xf4U)
    width = 4U;
  if (width > 1U) {
    if (!table_size_add(parser->cursor, width, &end))
      return false;
    if (!parser_ensure_end(parser, end) &&
        (parser->failure_category != TABLE_CATEGORY_NONE ||
         parser->allocation_failure))
      return false;
  }
  return true;
}

static bool parser_crlf(Parser *parser) {
  size_t next;
  if (!table_size_add(parser->cursor, 2U, &next)) {
    parser->allocation_failure = true;
    return false;
  }
  if (!parser_ensure_end(parser, next)) {
    return parser->failure_category == TABLE_CATEGORY_NONE &&
           !parser->allocation_failure &&
           parser->cursor + 1U < parser->length &&
           parser->source[parser->cursor + 1U] == 0x0aU;
  }
  return parser->source[parser->cursor + 1U] == 0x0aU;
}

static TablePosition parser_position(const Parser *parser, size_t byte_length) {
  TablePosition position;
  position.byte_offset = (uint64_t)parser->cursor;
  position.byte_length = (uint64_t)byte_length;
  position.line = parser->line;
  position.column = parser->column;
  return position;
}

static bool parser_is_control(uint32_t scalar) {
  return scalar <= 0x1fU || scalar == 0x7fU;
}

static bool parser_is_delimiter(const Parser *parser, uint32_t scalar) {
  return scalar == (parser->table->mode == TABLE_MODE_CSV ? 0x2cU : 0x09U);
}

static bool parser_consume_scalar(Parser *parser, size_t width) {
  if (parser->header_bytes_precharged) {
    parser->header_bytes_precharged = false;
  } else if (!parser_charge_header_bytes(parser, width)) {
    return false;
  }
  parser->cursor += width;
  parser->column++;
  return true;
}

static bool parser_consume_line_ending(Parser *parser, bool crlf) {
  size_t width = crlf ? 2U : 1U;
  TableLineEnding ending;
  if (parser->header_bytes_precharged) {
    parser->header_bytes_precharged = false;
  } else if (!parser_charge_header_bytes(parser, width)) {
    return false;
  }
  if (!parser_charge_metadata(parser, 1U)) {
    return false;
  }
  if (parser->tree != NULL) {
    ending.span.byte_offset = (uint64_t)parser->cursor;
    ending.span.byte_length = (uint64_t)width;
    ending.crlf = crlf;
    if (!tree_push_line_ending(parser->tree, ending)) {
      return false;
    }
  }
  parser->cursor += width;
  parser->line++;
  parser->column = 1U;
  return true;
}

static bool parser_begin_record(Parser *parser) {
  parser->record_start = parser->cursor;
  parser->record_position = parser_position(parser, 0U);
  parser->record_first_field =
      parser->tree == NULL ? 0U : parser->tree->field_count;
  parser->record_end = parser->cursor;
  parser->fields_count = 0U;
  parser->field_start = parser->cursor;
  parser->field_position = parser_position(parser, 0U);
  parser->field_quoted = false;
  parser->field_value.length = 0U;
  return true;
}

static bool parser_begin_next_field(Parser *parser) {
  parser->field_start = parser->cursor;
  parser->field_position = parser_position(parser, 0U);
  parser->field_quoted = false;
  parser->field_value.length = 0U;
  return true;
}

static bool parser_commit_field(Parser *parser) {
  ParsedField field;
  size_t needed;
  uint64_t field_count;
  uint64_t total_fields;
  if (parser->fields_count == SIZE_MAX ||
      !table_size_add(parser->fields_count, 1U, &needed)) {
    return false;
  }
  field_count = (uint64_t)needed;
  if (field_count > (uint64_t)parser->options.limits.max_fields_per_record) {
    parser_resource(parser, limit_names[3]);
    return false;
  }
  if (parser->total_fields_committed == UINT64_MAX) {
    parser_resource(parser, limit_names[4]);
    return false;
  }
  total_fields = parser->total_fields_committed + 1U;
  if (total_fields > (uint64_t)parser->options.limits.max_total_fields) {
    parser_resource(parser, limit_names[4]);
    return false;
  }
  parser->total_fields_committed = total_fields;
  if (parser->tree != NULL && !parser_charge_metadata(parser, 1U)) {
    return false;
  }
  if (!reserve_array((void **)&parser->fields, &parser->fields_capacity, needed,
                     sizeof(*parser->fields))) {
    return false;
  }
  memset(&field, 0, sizeof(field));
  field.value.data = parser->field_value.data;
  field.value.length = parser->field_value.length;
  field.span.byte_offset = (uint64_t)parser->field_start;
  field.span.byte_length = (uint64_t)(parser->cursor - parser->field_start);
  field.position = parser->field_position;
  field.position.byte_length = field.span.byte_length;
  field.quoted = parser->field_quoted;
  parser->field_value.data = NULL;
  parser->field_value.length = 0U;
  parser->field_value.capacity = 0U;
  parser->fields[parser->fields_count++] = field;
  if (parser->tree != NULL) {
    TableSourceField source_field;
    source_field.span = field.span;
    source_field.position = field.position;
    source_field.quoted = field.quoted;
    if (!tree_push_field(parser->tree, source_field)) {
      return false;
    }
  }
  return true;
}

static bool parser_push_synthesized(Table *table, size_t row, size_t column) {
  TableSynthesizedCell *grown;
  if (table->synthesized_count == SIZE_MAX ||
      !reserve_array((void **)&table->synthesized, &table->synthesized_capacity,
                     table->synthesized_count + 1U,
                     sizeof(*table->synthesized))) {
    return false;
  }
  grown = table->synthesized;
  grown[table->synthesized_count].row = row;
  grown[table->synthesized_count].column = column;
  table->synthesized_count++;
  return true;
}

static bool parser_push_discarded(Table *table, size_t row, size_t column,
                                  size_t source_field) {
  TableDiscardedField *grown;
  if (table->discarded_count == SIZE_MAX ||
      !reserve_array((void **)&table->discarded, &table->discarded_capacity,
                     table->discarded_count + 1U, sizeof(*table->discarded))) {
    return false;
  }
  grown = table->discarded;
  grown[table->discarded_count].row = row;
  grown[table->discarded_count].column = column;
  grown[table->discarded_count].source_field = source_field;
  table->discarded_count++;
  return true;
}

static bool parser_header_duplicate(Parser *parser, size_t field_index,
                                    size_t *first_index) {
  size_t index;
  for (index = 0U; index < field_index; index++) {
    if (string_equal(&parser->fields[index].value,
                     &parser->fields[field_index].value)) {
      *first_index = index;
      return true;
    }
  }
  return false;
}

static bool parser_append_row(Parser *parser, TableRow row) {
  if (parser->table->row_count == SIZE_MAX ||
      !reserve_array(
          (void **)&parser->table->rows, &parser->table->rows_capacity,
          parser->table->row_count + 1U, sizeof(*parser->table->rows))) {
    return false;
  }
  parser->table->rows[parser->table->row_count++] = row;
  return true;
}

static bool parser_commit_record(Parser *parser) {
  bool is_header = parser->options.header == TABLE_HEADER_PRESENT &&
                   parser->records_committed == 0U;
  uint64_t next_record;
  uint64_t next_data_rows;
  size_t width = parser->fields_count;
  size_t index;
  if (parser->records_committed == UINT64_MAX) {
    parser_resource(parser, limit_names[1]);
    return false;
  }
  next_record = parser->records_committed + 1U;
  if (next_record > (uint64_t)parser->options.limits.max_records) {
    parser_resource(parser, limit_names[1]);
    return false;
  }
  if (!is_header) {
    if ((uint64_t)parser->table->row_count == UINT64_MAX) {
      parser_resource(parser, limit_names[2]);
      return false;
    }
    next_data_rows = (uint64_t)parser->table->row_count + 1U;
    if (next_data_rows > (uint64_t)parser->options.limits.max_data_rows) {
      parser_resource(parser, limit_names[2]);
      return false;
    }
  }
  if (!parser->has_row_width &&
      (uint64_t)width > (uint64_t)parser->options.limits.max_columns) {
    parser_resource(parser, limit_names[5]);
    return false;
  }
  if (parser->tree != NULL && !parser_charge_metadata(parser, 1U)) {
    return false;
  }
  if (is_header) {
    TableString *columns;
    size_t bytes;
    if (!table_size_mul(width, sizeof(*columns), &bytes)) {
      return false;
    }
    (void)bytes;
    columns = width == 0U ? NULL : table_calloc(width, sizeof(*columns));
    if (width != 0U && columns == NULL) {
      return false;
    }
    for (index = 0U; index < width; index++) {
      size_t first;
      if (parser->fields[index].value.length == 0U) {
        TablePosition position = parser->fields[index].position;
        position.byte_length = parser->fields[index].span.byte_length;
        parser_fail(parser, TABLE_CATEGORY_INVALID_HEADER, NULL, &position,
                    true, 0U, true, (uint64_t)index);
        table_dealloc(columns);
        return false;
      }
      if (parser_header_duplicate(parser, index, &first)) {
        TablePosition position = parser->fields[index].position;
        position.byte_length = parser->fields[index].span.byte_length;
        parser_fail(parser, TABLE_CATEGORY_DUPLICATE_COLUMN, NULL, &position,
                    true, 0U, true, (uint64_t)index);
        parser->error.has_first_occurrence = true;
        parser->error.first_occurrence = parser->fields[first].position;
        parser->error.first_occurrence.byte_length =
            parser->fields[first].span.byte_length;
        table_dealloc(columns);
        return false;
      }
    }
    for (index = 0U; index < width; index++) {
      columns[index] = parser->fields[index].value;
      parser->fields[index].value.data = NULL;
      parser->fields[index].value.length = 0U;
    }
    parser->table->columns = columns;
    parser->table->column_names_count = width;
    parser->table->columns_capacity = width;
    parser->table->column_count = width;
    parser->table->header_present = true;
    parser->row_width = (uint64_t)width;
    parser->has_row_width = true;
  } else {
    size_t expected;
    TableRow row;
    size_t effective;
    size_t cell_count;
    if (!parser->has_row_width) {
      parser->row_width = (uint64_t)width;
      parser->table->column_count = width;
      parser->has_row_width = true;
    }
    expected = (size_t)parser->row_width;
    if (width != expected) {
      bool can_pad =
          parser->table->ragged == TABLE_RAGGED_PAD_EMPTY && width < expected;
      bool can_truncate =
          parser->table->ragged == TABLE_RAGGED_TRUNCATE && width > expected;
      if (!can_pad && !can_truncate) {
        uint64_t length = (uint64_t)(parser->record_end - parser->record_start);
        parser_fail(parser, TABLE_CATEGORY_INVALID_ROW_WIDTH, NULL,
                    &parser->record_position, true, parser->records_committed,
                    width > expected, (uint64_t)expected);
        parser->error.position.byte_length = length;
        parser->error.has_widths = true;
        parser->error.expected_width = (uint64_t)expected;
        parser->error.actual_width = (uint64_t)width;
        return false;
      }
    }
    effective = width < expected ? expected : width;
    if (parser->table->ragged == TABLE_RAGGED_TRUNCATE && width > expected) {
      effective = expected;
    }
    if (!table_size_mul(effective, sizeof(*row.cells), &cell_count)) {
      return false;
    }
    (void)cell_count;
    row.cells =
        effective == 0U ? NULL : table_calloc(effective, sizeof(*row.cells));
    if (effective != 0U && row.cells == NULL) {
      return false;
    }
    row.count = effective;
    for (index = 0U; index < width && index < effective; index++) {
      row.cells[index] = parser->fields[index].value;
      parser->fields[index].value.data = NULL;
      parser->fields[index].value.length = 0U;
    }
    if (parser->table->ragged == TABLE_RAGGED_PAD_EMPTY && width < expected) {
      for (index = width; index < expected; index++) {
        if (!parser_push_synthesized(parser->table, parser->table->row_count,
                                     index)) {
          size_t cleanup;
          for (cleanup = 0U; cleanup < row.count; cleanup++) {
            string_destroy(&row.cells[cleanup]);
          }
          table_dealloc(row.cells);
          return false;
        }
      }
    }
    if (parser->table->ragged == TABLE_RAGGED_TRUNCATE && width > expected) {
      for (index = expected; index < width; index++) {
        if (!parser_push_discarded(parser->table, parser->table->row_count,
                                   index, index)) {
          size_t cleanup;
          for (cleanup = 0U; cleanup < row.count; cleanup++) {
            string_destroy(&row.cells[cleanup]);
          }
          table_dealloc(row.cells);
          return false;
        }
      }
    }
    if (!parser_append_row(parser, row)) {
      for (index = 0U; index < row.count; index++) {
        string_destroy(&row.cells[index]);
      }
      table_dealloc(row.cells);
      return false;
    }
  }
  if (parser->tree != NULL) {
    TableSourceRecord source_record;
    source_record.span.byte_offset = (uint64_t)parser->record_start;
    source_record.span.byte_length =
        (uint64_t)(parser->cursor - parser->record_start);
    source_record.first_field = parser->record_first_field;
    source_record.field_count = parser->fields_count;
    if (!tree_push_record(parser->tree, source_record)) {
      return false;
    }
  }
  parser->records_committed = next_record;
  parser_free_fields(parser);
  return true;
}

static bool parser_begin_quote(Parser *parser) {
  parser->field_quoted = true;
  parser->quote_start = parser->cursor;
  return parser_charge_metadata(parser, 1U);
}

static bool parser_close_quote(Parser *parser) {
  TableQuoteSpan span;
  if (parser->tree == NULL) {
    return true;
  }
  span.span.byte_offset = (uint64_t)parser->quote_start;
  span.span.byte_length = (uint64_t)(parser->cursor - parser->quote_start);
  return tree_push_quote(&parser->tree->quotes, &parser->tree->quote_count,
                         &parser->tree->quotes_capacity, span);
}

static bool parser_double_quote(Parser *parser, size_t quote_offset) {
  TableQuoteSpan span;
  if (!parser_charge_metadata(parser, 1U)) {
    return false;
  }
  if (parser->tree == NULL) {
    return true;
  }
  span.span.byte_offset = (uint64_t)quote_offset;
  span.span.byte_length = 2U;
  return tree_push_quote(&parser->tree->doubled_quotes,
                         &parser->tree->doubled_quote_count,
                         &parser->tree->doubled_quotes_capacity, span);
}

static bool parser_advance_bom(Parser *parser) {
  if (!parser_charge_metadata(parser, 1U) ||
      !parser_charge_header_bytes(parser, 0U)) {
    return false;
  }
  parser->cursor = 3U;
  parser->column++;
  return true;
}

static size_t diagnostic_size(const TableError *error) {
  size_t size = strlen(table_category_name(error->category));
  char number[32];
  int count;
#define ADD_NUMBER(value)                                                      \
  do {                                                                         \
    count = snprintf(number, sizeof(number), "%" PRIu64, (uint64_t)(value));   \
    if (count > 0 && (size_t)count <= SIZE_MAX - size)                         \
      size += (size_t)count;                                                   \
  } while (0)
  if (error->has_position) {
    ADD_NUMBER(error->position.byte_offset);
    ADD_NUMBER(error->position.byte_length);
    ADD_NUMBER(error->position.line);
    ADD_NUMBER(error->position.column);
  }
  if (error->has_record)
    ADD_NUMBER(error->record);
  if (error->has_field)
    ADD_NUMBER(error->field);
  if (error->has_limit && error->limit != NULL)
    size += strlen(error->limit);
  if (error->has_widths) {
    ADD_NUMBER(error->expected_width);
    ADD_NUMBER(error->actual_width);
  }
  if (error->has_first_occurrence) {
    ADD_NUMBER(error->first_occurrence.byte_offset);
    ADD_NUMBER(error->first_occurrence.byte_length);
    ADD_NUMBER(error->first_occurrence.line);
    ADD_NUMBER(error->first_occurrence.column);
  }
  if (error->has_expected_actual) {
    if (error->expected != NULL)
      size += strlen(error->expected);
    if (error->actual != NULL)
      size += strlen(error->actual);
  }
#undef ADD_NUMBER
  return size;
}

static void parser_finish_error(Parser *parser, TableError *error) {
  bool diagnostic_limit =
      parser->error.category == TABLE_CATEGORY_RESOURCE_LIMIT &&
      parser->error.has_limit && parser->error.limit != NULL &&
      strcmp(parser->error.limit, limit_names[12]) == 0;
  if (parser->failure_category == TABLE_CATEGORY_NONE) {
    return;
  }
  if (!diagnostic_limit &&
      diagnostic_size(&parser->error) >
          (size_t)parser->options.limits.max_diagnostic_bytes) {
    table_error_clear(&parser->error);
    parser->error.category = TABLE_CATEGORY_RESOURCE_LIMIT;
    parser->error.has_limit = true;
    parser->error.limit = limit_names[12];
  }
  if (error != NULL) {
    *error = parser->error;
  }
}

static bool parser_fail_utf8(Parser *parser) {
  TablePosition position = parser_position(parser, 1U);
  parser_fail(parser, TABLE_CATEGORY_INVALID_UTF8, NULL, &position, true,
              parser->records_committed, true, (uint64_t)parser->fields_count);
  return false;
}

static bool parser_fail_control(Parser *parser, size_t width) {
  TablePosition position = parser_position(parser, width);
  parser_fail(parser, TABLE_CATEGORY_INVALID_CONTROL, NULL, &position, true,
              parser->records_committed, true, (uint64_t)parser->fields_count);
  return false;
}

static bool parser_fail_bare_cr(Parser *parser) {
  TablePosition position = parser_position(parser, 1U);
  parser_fail(parser, TABLE_CATEGORY_INVALID_RECORD, NULL, &position, true,
              parser->records_committed, true, (uint64_t)parser->fields_count);
  return false;
}

static bool parser_emit_field(Parser *parser, uint32_t scalar, size_t width) {
  if (scalar == 0x09U && parser->table->mode == TABLE_MODE_CSV) {
    return parser_fail_control(parser, width);
  }
  if (parser_is_control(scalar) &&
      !(scalar == 0x09U && parser->table->mode == TABLE_MODE_TSV)) {
    return parser_fail_control(parser, width);
  }
  return parser_append_field_byte(parser, parser->source + parser->cursor,
                                  width, width);
}

static bool parser_parse(Parser *parser) {
  enum {
    STATE_START,
    STATE_FIELD_START,
    STATE_UNQUOTED,
    STATE_QUOTED,
    STATE_AFTER_QUOTE
  } state = STATE_START;
  bool has_leading_bom = false;
  if (!parser_ensure_end(parser, 1U) &&
      (parser->failure_category != TABLE_CATEGORY_NONE ||
       parser->allocation_failure))
    return false;
  if (parser->length >= 1U && parser->source[0] == 0xefU) {
    if (!parser_ensure_end(parser, 2U) &&
        (parser->failure_category != TABLE_CATEGORY_NONE ||
         parser->allocation_failure))
      return false;
    if (parser->length >= 2U && parser->source[1] == 0xbbU) {
      if (!parser_ensure_end(parser, 3U) &&
          (parser->failure_category != TABLE_CATEGORY_NONE ||
           parser->allocation_failure))
        return false;
      has_leading_bom = parser->length >= 3U && parser->source[2] == 0xbfU;
    }
  }
  if (has_leading_bom) {
    if (parser->tree != NULL) {
      parser->tree->has_bom = true;
    }
    if (!parser_advance_bom(parser)) {
      return false;
    }
  }
  while (true) {
    uint32_t scalar;
    size_t width;
    bool at_eof;
    if (!parser_prepare_scalar(parser))
      return false;
    at_eof = parser->cursor == parser->length &&
             (parser->reader == NULL || parser->reader_eof);
    if (state == STATE_START) {
      if (at_eof) {
        return true;
      }
      if (parser->source[parser->cursor] == 0x0aU ||
          parser->source[parser->cursor] == 0x0dU) {
        bool crlf =
            parser->source[parser->cursor] == 0x0dU && parser_crlf(parser);
        if (parser->failure_category != TABLE_CATEGORY_NONE ||
            parser->allocation_failure)
          return false;
        TablePosition position = parser_position(parser, crlf ? 2U : 1U);
        parser_fail(parser, TABLE_CATEGORY_INVALID_RECORD, NULL, &position,
                    true, parser->records_committed, true, 0U);
        return false;
      }
      if (!parser_utf8(parser, parser->cursor, &scalar, &width)) {
        return parser_fail_utf8(parser);
      }
      parser_begin_record(parser);
      state = STATE_FIELD_START;
      continue;
    }
    if (state == STATE_FIELD_START) {
      if (at_eof) {
        if (parser->fields_count == 0U) {
          return true;
        }
        parser->record_end = parser->cursor;
        if (!parser_commit_field(parser) || !parser_commit_record(parser)) {
          return false;
        }
        return true;
      }
      if (!parser_utf8(parser, parser->cursor, &scalar, &width)) {
        return parser_fail_utf8(parser);
      }
      if (scalar == 0x22U) {
        parser_begin_quote(parser);
        if (parser->failure_category != TABLE_CATEGORY_NONE ||
            !parser_consume_scalar(parser, 1U)) {
          return false;
        }
        state = STATE_QUOTED;
        continue;
      }
      if (parser_is_delimiter(parser, scalar)) {
        if (!parser_commit_field(parser) ||
            !parser_consume_scalar(parser, width)) {
          return false;
        }
        parser->record_end = parser->cursor;
        parser_begin_next_field(parser);
        continue;
      }
      if (scalar == 0x0aU || scalar == 0x0dU) {
        bool crlf = scalar == 0x0dU;
        if (crlf && !parser_crlf(parser)) {
          if (parser->failure_category != TABLE_CATEGORY_NONE ||
              parser->allocation_failure)
            return false;
          return parser_fail_bare_cr(parser);
        }
        if (parser->fields_count == 0U) {
          TablePosition position = parser_position(parser, crlf ? 2U : 1U);
          parser_fail(parser, TABLE_CATEGORY_INVALID_RECORD, NULL, &position,
                      true, parser->records_committed, true, 0U);
          return false;
        }
        parser->record_end = parser->cursor;
        if (!parser_commit_field(parser) ||
            !parser_consume_line_ending(parser, crlf) ||
            !parser_commit_record(parser)) {
          return false;
        }
        state = STATE_START;
        continue;
      }
      if (scalar == 0x22U) {
        TablePosition position = parser_position(parser, width);
        parser_fail(parser, TABLE_CATEGORY_INVALID_QUOTE, NULL, &position, true,
                    parser->records_committed, true,
                    (uint64_t)parser->fields_count);
        return false;
      }
      if (parser_is_control(scalar)) {
        return parser_fail_control(parser, width);
      }
      if (parser_is_delimiter(parser, scalar)) {
        continue;
      }
      if (!parser_emit_field(parser, scalar, width) ||
          !parser_consume_scalar(parser, width)) {
        return false;
      }
      state = STATE_UNQUOTED;
      continue;
    }
    if (state == STATE_UNQUOTED) {
      if (at_eof) {
        parser->record_end = parser->cursor;
        if (!parser_commit_field(parser) || !parser_commit_record(parser)) {
          return false;
        }
        return true;
      }
      if (!parser_utf8(parser, parser->cursor, &scalar, &width)) {
        return parser_fail_utf8(parser);
      }
      if (parser_is_delimiter(parser, scalar)) {
        if (!parser_commit_field(parser) ||
            !parser_consume_scalar(parser, width)) {
          return false;
        }
        parser->record_end = parser->cursor;
        parser_begin_next_field(parser);
        state = STATE_FIELD_START;
        continue;
      }
      if (scalar == 0x0aU || scalar == 0x0dU) {
        bool crlf = scalar == 0x0dU;
        if (crlf && !parser_crlf(parser)) {
          if (parser->failure_category != TABLE_CATEGORY_NONE ||
              parser->allocation_failure)
            return false;
          return parser_fail_bare_cr(parser);
        }
        parser->record_end = parser->cursor;
        if (!parser_commit_field(parser) ||
            !parser_consume_line_ending(parser, crlf) ||
            !parser_commit_record(parser)) {
          return false;
        }
        state = STATE_START;
        continue;
      }
      if (scalar == 0x22U) {
        TablePosition position = parser_position(parser, width);
        parser_fail(parser, TABLE_CATEGORY_INVALID_QUOTE, NULL, &position, true,
                    parser->records_committed, true,
                    (uint64_t)parser->fields_count);
        return false;
      }
      if (!parser_emit_field(parser, scalar, width) ||
          !parser_consume_scalar(parser, width)) {
        return false;
      }
      continue;
    }
    if (state == STATE_QUOTED) {
      if (at_eof) {
        TablePosition position = parser_position(parser, 0U);
        parser_fail(parser, TABLE_CATEGORY_UNTERMINATED_QUOTED_FIELD, NULL,
                    &position, true, parser->records_committed, true,
                    (uint64_t)parser->fields_count);
        return false;
      }
      if (!parser_utf8(parser, parser->cursor, &scalar, &width)) {
        return parser_fail_utf8(parser);
      }
      if (scalar == 0x22U) {
        if (!parser_consume_scalar(parser, 1U)) {
          return false;
        }
        state = STATE_AFTER_QUOTE;
        continue;
      }
      if (scalar == 0x0aU || scalar == 0x0dU) {
        bool crlf = scalar == 0x0dU;
        static const unsigned char line_feed = 0x0aU;
        if (crlf && !parser_crlf(parser)) {
          if (parser->failure_category != TABLE_CATEGORY_NONE ||
              parser->allocation_failure)
            return false;
          return parser_fail_bare_cr(parser);
        }
        if (!parser_append_field_byte(parser, &line_feed, 1U, crlf ? 2U : 1U) ||
            !parser_consume_line_ending(parser, crlf)) {
          return false;
        }
        continue;
      }
      if (!parser_emit_field(parser, scalar, width) ||
          !parser_consume_scalar(parser, width)) {
        return false;
      }
      continue;
    }
    if (state == STATE_AFTER_QUOTE) {
      if (at_eof) {
        parser->record_end = parser->cursor;
        if (!parser_close_quote(parser) || !parser_commit_field(parser) ||
            !parser_commit_record(parser)) {
          return false;
        }
        return true;
      }
      if (!parser_utf8(parser, parser->cursor, &scalar, &width)) {
        return parser_fail_utf8(parser);
      }
      if (scalar == 0x22U) {
        size_t quote_offset = parser->cursor - 1U;
        static const unsigned char quote = 0x22U;
        if (!parser_append_field_byte(parser, &quote, 1U, 1U) ||
            !parser_double_quote(parser, quote_offset) ||
            !parser_consume_scalar(parser, 1U)) {
          return false;
        }
        state = STATE_QUOTED;
        continue;
      }
      if (parser_is_delimiter(parser, scalar)) {
        if (!parser_close_quote(parser) || !parser_commit_field(parser) ||
            !parser_consume_scalar(parser, width)) {
          return false;
        }
        parser->record_end = parser->cursor;
        parser_begin_next_field(parser);
        state = STATE_FIELD_START;
        continue;
      }
      if (scalar == 0x0aU || scalar == 0x0dU) {
        bool crlf = scalar == 0x0dU;
        if (crlf && !parser_crlf(parser)) {
          if (parser->failure_category != TABLE_CATEGORY_NONE ||
              parser->allocation_failure)
            return false;
          return parser_fail_bare_cr(parser);
        }
        parser->record_end = parser->cursor;
        if (!parser_close_quote(parser) || !parser_commit_field(parser) ||
            !parser_consume_line_ending(parser, crlf) ||
            !parser_commit_record(parser)) {
          return false;
        }
        state = STATE_START;
        continue;
      }
      TablePosition position = parser_position(parser, width);
      parser_fail(parser, TABLE_CATEGORY_INVALID_QUOTE, NULL, &position, true,
                  parser->records_committed, true,
                  (uint64_t)parser->fields_count);
      return false;
    }
  }
}

static bool options_normalize(const TableOptions *source, bool file_api,
                              TableOptions *normalized, TableError *error) {
  TableOptions defaults = table_default_options();
  const char *invalid_limit = NULL;
  *normalized = source == NULL ? defaults : *source;
  if (normalized->mode != TABLE_MODE_CSV &&
      normalized->mode != TABLE_MODE_TSV &&
      !(file_api && normalized->mode == TABLE_MODE_AUTO)) {
    if (error != NULL)
      error->category = TABLE_CATEGORY_INVALID_MODE;
    return false;
  }
  if ((unsigned int)normalized->header > (unsigned int)TABLE_HEADER_PRESENT ||
      (unsigned int)normalized->ragged > (unsigned int)TABLE_RAGGED_TRUNCATE) {
    if (error != NULL)
      error->category = TABLE_CATEGORY_INVALID_MODE;
    return false;
  }
  if (!table_normalize_limits(&normalized->limits, &normalized->limits,
                              &invalid_limit)) {
    if (error != NULL) {
      error->category = TABLE_CATEGORY_INVALID_MODE;
      error->has_limit = true;
      error->limit = invalid_limit;
    }
    return false;
  }
  return true;
}

static TableStatus parse_internal(const unsigned char *source, size_t length,
                                  const TableOptions *options, Table *result,
                                  TableSourceTree *tree, TableError *error) {
  Parser parser;
  TableOptions normalized;
  Table temporary_table;
  TableSourceTree temporary_tree;
  size_t retained_size;
  bool parsed;
  table_error_clear(error);
  if (result == NULL || (length != 0U && source == NULL)) {
    if (error != NULL)
      error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  if (!options_normalize(options, false, &normalized, error)) {
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  table_init(&temporary_table);
  table_source_tree_init(&temporary_tree);
  temporary_table.mode = normalized.mode;
  temporary_table.ragged = normalized.ragged;
  memset(&parser, 0, sizeof(parser));
  parser.source = source;
  parser.length = length;
  parser.line = 1U;
  parser.column = 1U;
  parser.options = normalized;
  parser.table = &temporary_table;
  parser.tree = tree == NULL ? NULL : &temporary_tree;
  parsed = parser_parse(&parser);
  if (!parsed) {
    parser_finish_error(&parser, error);
    parser_free_fields(&parser);
    table_destroy(&temporary_table);
    table_source_tree_destroy(&temporary_tree);
    return parser.failure_category == TABLE_CATEGORY_NONE
               ? TABLE_STATUS_NO_MEMORY
               : TABLE_STATUS_ERROR;
  }
  parser_free_fields(&parser);
  if (tree != NULL) {
    if (!table_size_add(length, 0U, &retained_size)) {
      table_destroy(&temporary_table);
      table_source_tree_destroy(&temporary_tree);
      return TABLE_STATUS_ERROR;
    }
    if (retained_size != 0U) {
      temporary_tree.source = table_alloc(retained_size);
      if (temporary_tree.source == NULL) {
        table_destroy(&temporary_table);
        table_source_tree_destroy(&temporary_tree);
        return TABLE_STATUS_NO_MEMORY;
      }
      memcpy(temporary_tree.source, source, retained_size);
    }
    temporary_tree.source_length = retained_size;
    temporary_tree.table = temporary_table;
    memset(&temporary_table, 0, sizeof(temporary_table));
    temporary_tree.table._initialized = TABLE_MAGIC;
    if (tree->_initialized == TABLE_TREE_MAGIC) {
      table_source_tree_destroy(tree);
    }
    *tree = temporary_tree;
  } else {
    if (result->_initialized == TABLE_MAGIC) {
      table_destroy(result);
    }
    *result = temporary_table;
  }
  return TABLE_STATUS_OK;
}

TableStatus table_parse(const unsigned char *source, size_t length,
                        const TableOptions *options, Table *result,
                        TableError *error) {
  return parse_internal(source, length, options, result, NULL, error);
}

TableStatus table_parse_lossless(const unsigned char *source, size_t length,
                                 const TableOptions *options,
                                 TableSourceTree *result, TableError *error) {
  if (result == NULL) {
    table_error_clear(error);
    if (error != NULL)
      error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  return parse_internal(source, length, options, &result->table, result, error);
}

static TableStatus parse_reader_internal(const TableReader *reader,
                                         const TableOptions *options,
                                         Table *result, TableSourceTree *tree,
                                         TableError *error) {
  Parser parser;
  TableOptions normalized;
  Table temporary_table;
  TableSourceTree temporary_tree;
  bool parsed;
  table_error_clear(error);
  if (reader == NULL || reader->peek == NULL || reader->consume == NULL ||
      result == NULL) {
    if (error != NULL)
      error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  if (!options_normalize(options, false, &normalized, error)) {
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  table_init(&temporary_table);
  table_source_tree_init(&temporary_tree);
  temporary_table.mode = normalized.mode;
  temporary_table.ragged = normalized.ragged;
  memset(&parser, 0, sizeof(parser));
  parser.reader = reader;
  parser.options = normalized;
  parser.table = &temporary_table;
  parser.tree = tree == NULL ? NULL : &temporary_tree;
  parser.line = 1U;
  parser.column = 1U;
  parsed = parser_parse(&parser);
  if (!parsed) {
    parser_finish_error(&parser, error);
    TableCategory failure_category = parser.error.category;
    parser_free_fields(&parser);
    table_dealloc(parser.reader_data);
    table_destroy(&temporary_table);
    table_source_tree_destroy(&temporary_tree);
    if (failure_category == TABLE_CATEGORY_IO_FAILURE)
      return TABLE_STATUS_IO_FAILURE;
    return failure_category == TABLE_CATEGORY_NONE ? TABLE_STATUS_NO_MEMORY
                                                   : TABLE_STATUS_ERROR;
  }
  parser_free_fields(&parser);
  if (tree != NULL) {
    temporary_tree.table = temporary_table;
    memset(&temporary_table, 0, sizeof(temporary_table));
    temporary_tree.table._initialized = TABLE_MAGIC;
    temporary_tree.source = parser.reader_data;
    temporary_tree.source_length = parser.length;
    parser.reader_data = NULL;
    if (tree->_initialized == TABLE_TREE_MAGIC)
      table_source_tree_destroy(tree);
    *tree = temporary_tree;
  } else {
    table_dealloc(parser.reader_data);
    if (result->_initialized == TABLE_MAGIC)
      table_destroy(result);
    *result = temporary_table;
  }
  return TABLE_STATUS_OK;
}

TableStatus table_parse_reader(const TableReader *reader,
                               const TableOptions *options, Table *result,
                               TableError *error) {
  return parse_reader_internal(reader, options, result, NULL, error);
}

TableStatus table_parse_reader_lossless(const TableReader *reader,
                                        const TableOptions *options,
                                        TableSourceTree *result,
                                        TableError *error) {
  if (result == NULL) {
    table_error_clear(error);
    if (error != NULL)
      error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  return parse_reader_internal(reader, options, &result->table, result, error);
}

static TableMode resolve_file_mode(const char *path, TableMode requested,
                                   TableError *error) {
  const char *extension;
  if (requested != TABLE_MODE_AUTO) {
    return requested;
  }
  extension = path == NULL ? NULL : strrchr(path, '.');
  if (extension == NULL) {
    if (error != NULL)
      error->category = TABLE_CATEGORY_INVALID_MODE;
    return TABLE_MODE_AUTO;
  }
  if (strlen(extension) == 4U && extension[0] == '.' &&
      (tolower((unsigned char)extension[1]) == 'c' ||
       tolower((unsigned char)extension[1]) == 't') &&
      tolower((unsigned char)extension[2]) == 's' &&
      tolower((unsigned char)extension[3]) == 'v') {
    return tolower((unsigned char)extension[1]) == 'c' ? TABLE_MODE_CSV
                                                       : TABLE_MODE_TSV;
  }
  if (error != NULL)
    error->category = TABLE_CATEGORY_INVALID_MODE;
  return TABLE_MODE_AUTO;
}

typedef struct FileSource {
  FILE *file;
} FileSource;

static TableStatus file_peek(void *context, unsigned char *byte) {
  FileSource *source = context;
  int value = fgetc(source->file);
  if (value == EOF) {
    return ferror(source->file) ? TABLE_STATUS_IO_FAILURE : TABLE_STATUS_EOF;
  }
  if (ungetc(value, source->file) == EOF)
    return TABLE_STATUS_IO_FAILURE;
  *byte = (unsigned char)value;
  return TABLE_STATUS_OK;
}

static TableStatus file_consume(void *context, size_t count) {
  FileSource *source = context;
  size_t index;
  if (count != 1U)
    return TABLE_STATUS_IO_FAILURE;
  for (index = 0U; index < count; index++) {
    if (fgetc(source->file) == EOF)
      return TABLE_STATUS_IO_FAILURE;
  }
  return TABLE_STATUS_OK;
}

static TableStatus parse_file_internal(const char *path,
                                       const TableOptions *options,
                                       Table *table, TableSourceTree *tree,
                                       TableError *error) {
  TableOptions normalized;
  Table temporary_table;
  TableSourceTree temporary_tree;
  FileSource file_source;
  TableReader reader;
  TableStatus status;
  TableMode mode;
  table_error_clear(error);
  if (path == NULL || (tree == NULL && table == NULL)) {
    if (error != NULL)
      error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  if (!options_normalize(options, true, &normalized, error)) {
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  mode = resolve_file_mode(path, normalized.mode, error);
  if (mode == TABLE_MODE_AUTO) {
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  normalized.mode = mode;
  file_source.file = fopen(path, "rb");
  if (file_source.file == NULL) {
    if (error != NULL)
      error->category = TABLE_CATEGORY_IO_FAILURE;
    return TABLE_STATUS_IO_FAILURE;
  }
  reader.context = &file_source;
  reader.peek = file_peek;
  reader.consume = file_consume;
  table_init(&temporary_table);
  table_source_tree_init(&temporary_tree);
  status = tree == NULL ? parse_reader_internal(&reader, &normalized,
                                                &temporary_table, NULL, error)
                        : parse_reader_internal(&reader, &normalized,
                                                &temporary_tree.table,
                                                &temporary_tree, error);
  if (fclose(file_source.file) != 0 && status == TABLE_STATUS_OK) {
    status = TABLE_STATUS_IO_FAILURE;
    if (error != NULL) {
      table_error_clear(error);
      error->category = TABLE_CATEGORY_IO_FAILURE;
    }
  }
  if (status == TABLE_STATUS_OK) {
    if (tree == NULL) {
      if (table->_initialized == TABLE_MAGIC)
        table_destroy(table);
      *table = temporary_table;
    } else {
      if (tree->_initialized == TABLE_TREE_MAGIC)
        table_source_tree_destroy(tree);
      *tree = temporary_tree;
    }
  } else {
    table_destroy(&temporary_table);
    table_source_tree_destroy(&temporary_tree);
  }
  return status;
}

TableStatus table_parse_file(const char *path, const TableOptions *options,
                             Table *result, TableError *error) {
  return parse_file_internal(path, options, result, NULL, error);
}

TableStatus table_parse_file_lossless(const char *path,
                                      const TableOptions *options,
                                      TableSourceTree *result,
                                      TableError *error) {
  if (result == NULL) {
    table_error_clear(error);
    if (error != NULL)
      error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  return parse_file_internal(path, options, &result->table, result, error);
}

TableStatus table_unmarshal(const unsigned char *source, size_t length,
                            const TableOptions *options, Table *destination,
                            TableError *error) {
  Table temporary;
  TableStatus status;
  if (destination == NULL) {
    table_error_clear(error);
    if (error != NULL)
      error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  table_init(&temporary);
  status = table_parse(source, length, options, &temporary, error);
  if (status == TABLE_STATUS_OK) {
    if (destination->_initialized == TABLE_MAGIC) {
      table_destroy(destination);
    }
    *destination = temporary;
  }
  return status;
}

static TableCategory semantic_string_category(TableMode mode,
                                              const TableString *string) {
  Parser parser;
  size_t offset = 0U;
  if (string->length != 0U && string->data == NULL)
    return TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
  memset(&parser, 0, sizeof(parser));
  parser.source = string->data;
  parser.length = string->length;
  while (offset < string->length) {
    uint32_t scalar;
    size_t width;
    parser.cursor = offset;
    if (!parser_utf8(&parser, offset, &scalar, &width))
      return TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    if (scalar == 0x0dU || scalar == 0x7fU ||
        (scalar <= 0x1fU && scalar != 0x0aU &&
         !(mode == TABLE_MODE_TSV && scalar == 0x09U)))
      return TABLE_CATEGORY_INVALID_CONTROL;
    offset += width;
  }
  return TABLE_CATEGORY_NONE;
}

static bool output_add(size_t *size, size_t amount) {
  return table_size_add(*size, amount, size);
}

static bool count_field(const TableString *field, TableMode mode,
                        bool singleton, bool leading_bom_quote, size_t *size,
                        TableCategory *failure_category) {
  bool quote = singleton || leading_bom_quote;
  size_t index = 0U;
  TableCategory category = semantic_string_category(mode, field);
  if (category != TABLE_CATEGORY_NONE) {
    *failure_category = category;
    return false;
  }
  while (index < field->length) {
    unsigned char byte = field->data[index];
    if (byte == (mode == TABLE_MODE_CSV ? 0x2cU : 0x09U) || byte == 0x22U ||
        byte == 0x0aU) {
      quote = true;
    }
    index++;
  }
  if (quote) {
    for (index = 0U; index < field->length; index++) {
      if (field->data[index] == 0x22U && !output_add(size, 1U)) {
        return false;
      }
    }
    if (!output_add(size, 2U))
      return false;
  }
  return output_add(size, field->length);
}

static bool count_record(const TableString *fields, size_t count,
                         TableMode mode, bool first_record, size_t *size,
                         TableCategory *failure_category) {
  size_t index;
  if (count == 0U || fields == NULL)
    return false;
  for (index = 0U; index < count; index++) {
    bool leading_bom_quote =
        first_record && index == 0U && fields[index].data != NULL &&
        fields[index].length >= 3U && fields[index].data[0] == 0xefU &&
        fields[index].data[1] == 0xbbU && fields[index].data[2] == 0xbfU;
    if (index != 0U && !output_add(size, 1U))
      return false;
    if (!count_field(&fields[index], mode,
                     count == 1U && fields[index].length == 0U,
                     leading_bom_quote, size, failure_category)) {
      return false;
    }
  }
  return output_add(size, 1U);
}

static bool write_field(unsigned char *output, size_t *offset,
                        const TableString *field, TableMode mode,
                        bool singleton, bool leading_bom_quote) {
  bool quote = singleton || leading_bom_quote;
  size_t index;
  for (index = 0U; index < field->length; index++) {
    unsigned char byte = field->data[index];
    if (byte == (mode == TABLE_MODE_CSV ? 0x2cU : 0x09U) || byte == 0x22U ||
        byte == 0x0aU) {
      quote = true;
    }
  }
  if (quote)
    output[(*offset)++] = 0x22U;
  for (index = 0U; index < field->length; index++) {
    unsigned char byte = field->data[index];
    output[(*offset)++] = byte;
    if (quote && byte == 0x22U)
      output[(*offset)++] = 0x22U;
  }
  if (quote)
    output[(*offset)++] = 0x22U;
  return true;
}

static void write_record(unsigned char *output, size_t *offset,
                         const TableString *fields, size_t count,
                         TableMode mode, bool first_record) {
  size_t index;
  for (index = 0U; index < count; index++) {
    bool leading_bom_quote =
        first_record && index == 0U && fields[index].length >= 3U &&
        fields[index].data[0] == 0xefU && fields[index].data[1] == 0xbbU &&
        fields[index].data[2] == 0xbfU;
    if (index != 0U)
      output[(*offset)++] = mode == TABLE_MODE_CSV ? 0x2cU : 0x09U;
    (void)write_field(output, offset, &fields[index], mode,
                      count == 1U && fields[index].length == 0U,
                      leading_bom_quote);
  }
  output[(*offset)++] = 0x0aU;
}

static TableStatus canonical_with_limits(const Table *table,
                                         const TableLimits *limits,
                                         TableBytes *result,
                                         TableError *error) {
  size_t size = 0U;
  size_t offset = 0U;
  size_t row_index;
  bool have_records;
  unsigned char *output;
  TableLimits normalized;
  const char *invalid_limit = NULL;
  table_error_clear(error);
  if (result == NULL) {
    if (error != NULL)
      error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  result->data = NULL;
  result->length = 0U;
  if (!table_normalize_limits(limits, &normalized, &invalid_limit)) {
    if (error != NULL) {
      error->category = TABLE_CATEGORY_INVALID_MODE;
      error->has_limit = true;
      error->limit = invalid_limit;
    }
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  if (!table_is_valid(table)) {
    if (error != NULL)
      error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  have_records = table->header_present || table->row_count != 0U;
  if (table->header_present) {
    size_t column;
    TableCategory failure_category =
        TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    if (table->column_names_count == 0U ||
        table->column_count != table->column_names_count ||
        table->columns == NULL ||
        !count_record(table->columns, table->column_names_count, table->mode,
                      true, &size, &failure_category)) {
      if (error != NULL)
        error->category = failure_category;
      return TABLE_STATUS_ERROR;
    }
    for (column = 0U; column < table->column_names_count; column++) {
      size_t previous;
      if (table->columns[column].length == 0U) {
        if (error != NULL)
          error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
        return TABLE_STATUS_ERROR;
      }
      for (previous = 0U; previous < column; previous++) {
        if (string_equal(&table->columns[column], &table->columns[previous])) {
          if (error != NULL)
            error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
          return TABLE_STATUS_ERROR;
        }
      }
    }
  }
  if (table->row_count != 0U && table->rows == NULL) {
    if (error != NULL)
      error->category = TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    return TABLE_STATUS_ERROR;
  }
  for (row_index = 0U; row_index < table->row_count; row_index++) {
    const TableRow *row = &table->rows[row_index];
    TableCategory failure_category =
        TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    if (row->count == 0U || row->cells == NULL ||
        row->count != table->column_count ||
        !count_record(row->cells, row->count, table->mode,
                      !table->header_present && row_index == 0U, &size,
                      &failure_category)) {
      if (error != NULL)
        error->category = failure_category;
      return TABLE_STATUS_ERROR;
    }
  }
  if ((uint64_t)size > (uint64_t)normalized.max_canonical_output_bytes) {
    if (error != NULL) {
      error->category = TABLE_CATEGORY_RESOURCE_LIMIT;
      error->has_limit = true;
      error->limit = limit_names[13];
    }
    return TABLE_STATUS_ERROR;
  }
  if (!have_records)
    return TABLE_STATUS_OK;
  output = table_alloc(size);
  if (output == NULL)
    return TABLE_STATUS_NO_MEMORY;
  if (table->header_present) {
    write_record(output, &offset, table->columns, table->column_names_count,
                 table->mode, true);
  }
  for (row_index = 0U; row_index < table->row_count; row_index++) {
    write_record(output, &offset, table->rows[row_index].cells,
                 table->rows[row_index].count, table->mode,
                 !table->header_present && row_index == 0U);
  }
  result->data = output;
  result->length = offset;
  return TABLE_STATUS_OK;
}

TableStatus table_canonical_bytes(const Table *table, const TableLimits *limits,
                                  TableBytes *result, TableError *error) {
  return canonical_with_limits(table, limits, result, error);
}

TableStatus table_marshal(const Table *table, const TableOptions *options,
                          TableBytes *result, TableError *error) {
  TableOptions defaults = table_default_options();
  TableMode mode = options == NULL ? defaults.mode : options->mode;
  TableLimits limits;
  const char *invalid_limit = NULL;
  table_error_clear(error);
  if (result != NULL) {
    result->data = NULL;
    result->length = 0U;
  }
  if (mode != TABLE_MODE_CSV && mode != TABLE_MODE_TSV) {
    if (error != NULL)
      error->category = TABLE_CATEGORY_INVALID_MODE;
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  if (!table_normalize_limits(options == NULL ? &defaults.limits
                                              : &options->limits,
                              &limits, &invalid_limit)) {
    if (error != NULL) {
      error->category = TABLE_CATEGORY_INVALID_MODE;
      error->has_limit = true;
      error->limit = invalid_limit;
    }
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  if (!table_is_valid(table) || mode != table->mode) {
    if (error != NULL)
      error->category = table_is_valid(table)
                            ? TABLE_CATEGORY_INVALID_MODE
                            : TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION;
    return TABLE_STATUS_INVALID_ARGUMENT;
  }
  return canonical_with_limits(table, &limits, result, error);
}

void table_bytes_destroy(TableBytes *bytes) {
  if (bytes != NULL) {
    table_dealloc(bytes->data);
    bytes->data = NULL;
    bytes->length = 0U;
  }
}

bool table_source_identity_copy(const TableSourceTree *tree,
                                TableBytes *result) {
  unsigned char *copy;
  if (tree == NULL || tree->_initialized != TABLE_TREE_MAGIC ||
      result == NULL) {
    return false;
  }
  copy = tree->source_length == 0U ? NULL : table_alloc(tree->source_length);
  if (tree->source_length != 0U && copy == NULL)
    return false;
  if (tree->source_length != 0U)
    memcpy(copy, tree->source, tree->source_length);
  result->data = copy;
  result->length = tree->source_length;
  return true;
}

bool table_source_record_span(const TableSourceTree *tree, size_t record,
                              TableSourceSpan *span) {
  if (tree == NULL || tree->_initialized != TABLE_TREE_MAGIC || span == NULL ||
      record >= tree->record_count)
    return false;
  *span = tree->records[record].span;
  return true;
}

bool table_source_field_span(const TableSourceTree *tree, size_t record,
                             size_t field, TableSourceSpan *span) {
  size_t index;
  if (tree == NULL || tree->_initialized != TABLE_TREE_MAGIC || span == NULL ||
      record >= tree->record_count ||
      field >= tree->records[record].field_count) {
    return false;
  }
  if (!table_size_add(tree->records[record].first_field, field, &index) ||
      index >= tree->field_count)
    return false;
  *span = tree->fields[index].span;
  return true;
}

bool table_source_cell_span(const TableSourceTree *tree, size_t row,
                            size_t column, TableSourceSpan *span) {
  size_t record;
  if (tree == NULL || tree->_initialized != TABLE_TREE_MAGIC || span == NULL ||
      row >= tree->table.row_count || column >= tree->table.rows[row].count) {
    return false;
  }
  if (!table_size_add(row, tree->table.header_present ? 1U : 0U, &record)) {
    return false;
  }
  if (record >= tree->record_count ||
      column >= tree->records[record].field_count)
    return false;
  return table_source_field_span(tree, record, column, span);
}

bool table_source_tree_has_bom(const TableSourceTree *tree) {
  return tree != NULL && tree->_initialized == TABLE_TREE_MAGIC &&
         tree->has_bom;
}

size_t table_source_tree_length(const TableSourceTree *tree) {
  return tree != NULL && tree->_initialized == TABLE_TREE_MAGIC
             ? tree->source_length
             : 0U;
}

const Table *table_source_tree_table(const TableSourceTree *tree) {
  return tree != NULL && tree->_initialized == TABLE_TREE_MAGIC ? &tree->table
                                                                : NULL;
}
