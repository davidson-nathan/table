#ifndef TABLE_C_TABLE_H
#define TABLE_C_TABLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum TableMode {
  TABLE_MODE_CSV = 0,
  TABLE_MODE_TSV = 1,
  TABLE_MODE_AUTO = 2
} TableMode;

typedef enum TableHeaderMode {
  TABLE_HEADER_ABSENT = 0,
  TABLE_HEADER_PRESENT = 1
} TableHeaderMode;

typedef enum TableRaggedPolicy {
  TABLE_RAGGED_ERROR = 0,
  TABLE_RAGGED_PAD_EMPTY = 1,
  TABLE_RAGGED_TRUNCATE = 2
} TableRaggedPolicy;

typedef enum TableCategory {
  TABLE_CATEGORY_NONE = 0,
  TABLE_CATEGORY_INVALID_UTF8,
  TABLE_CATEGORY_INVALID_MODE,
  TABLE_CATEGORY_UNEXPECTED_TOKEN,
  TABLE_CATEGORY_INVALID_QUOTE,
  TABLE_CATEGORY_UNTERMINATED_QUOTED_FIELD,
  TABLE_CATEGORY_INVALID_CONTROL,
  TABLE_CATEGORY_INVALID_RECORD,
  TABLE_CATEGORY_INVALID_HEADER,
  TABLE_CATEGORY_DUPLICATE_COLUMN,
  TABLE_CATEGORY_INVALID_ROW_WIDTH,
  TABLE_CATEGORY_RESOURCE_LIMIT,
  TABLE_CATEGORY_UNSUPPORTED_REPRESENTATION,
  TABLE_CATEGORY_IO_FAILURE,
  TABLE_CATEGORY_OUTPUT_FAILURE
} TableCategory;

typedef enum TableStatus {
  TABLE_STATUS_OK = 0,
  TABLE_STATUS_INVALID_ARGUMENT,
  TABLE_STATUS_ERROR,
  TABLE_STATUS_NO_MEMORY,
  TABLE_STATUS_IO_FAILURE,
  TABLE_STATUS_EOF
} TableStatus;

typedef struct TableLimits {
  int64_t max_input_bytes;
  int64_t max_records;
  int64_t max_data_rows;
  int64_t max_fields_per_record;
  int64_t max_total_fields;
  int64_t max_columns;
  int64_t max_header_bytes;
  int64_t max_cell_bytes;
  int64_t max_total_cell_bytes;
  int64_t max_retained_source_bytes;
  int64_t max_syntax_metadata_units;
  int64_t max_diagnostics;
  int64_t max_diagnostic_bytes;
  int64_t max_canonical_output_bytes;
} TableLimits;

typedef struct TableOptions {
  TableMode mode;
  TableHeaderMode header;
  TableRaggedPolicy ragged;
  TableLimits limits;
} TableOptions;

typedef struct TableString {
  unsigned char *data;
  size_t length;
} TableString;

typedef struct TableRow {
  TableString *cells;
  size_t count;
} TableRow;

typedef struct TableSynthesizedCell {
  size_t row;
  size_t column;
} TableSynthesizedCell;

typedef struct TableDiscardedField {
  size_t row;
  size_t column;
  size_t source_field;
} TableDiscardedField;

typedef struct Table {
  uint32_t _initialized;
  TableMode mode;
  bool header_present;
  size_t column_count;
  TableString *columns;
  size_t column_names_count;
  size_t columns_capacity;
  TableRow *rows;
  size_t row_count;
  size_t rows_capacity;
  TableRaggedPolicy ragged;
  TableSynthesizedCell *synthesized;
  size_t synthesized_count;
  size_t synthesized_capacity;
  TableDiscardedField *discarded;
  size_t discarded_count;
  size_t discarded_capacity;
} Table;

typedef struct TablePosition {
  uint64_t byte_offset;
  uint64_t byte_length;
  uint64_t line;
  uint64_t column;
} TablePosition;

typedef struct TableError {
  TableCategory category;
  bool has_position;
  TablePosition position;
  bool has_record;
  uint64_t record;
  bool has_field;
  uint64_t field;
  bool has_limit;
  const char *limit;
  bool has_widths;
  uint64_t expected_width;
  uint64_t actual_width;
  bool has_first_occurrence;
  TablePosition first_occurrence;
  bool has_expected_actual;
  const char *expected;
  const char *actual;
} TableError;

typedef struct TableSourceSpan {
  uint64_t byte_offset;
  uint64_t byte_length;
} TableSourceSpan;

typedef struct TableSourceRecord {
  TableSourceSpan span;
  size_t first_field;
  size_t field_count;
} TableSourceRecord;

typedef struct TableSourceField {
  TableSourceSpan span;
  TablePosition position;
  bool quoted;
} TableSourceField;

typedef struct TableQuoteSpan {
  TableSourceSpan span;
} TableQuoteSpan;

typedef struct TableLineEnding {
  TableSourceSpan span;
  bool crlf;
} TableLineEnding;

typedef struct TableSourceTree {
  uint32_t _initialized;
  Table table;
  unsigned char *source;
  size_t source_length;
  bool has_bom;
  TableSourceRecord *records;
  size_t record_count;
  size_t records_capacity;
  TableSourceField *fields;
  size_t field_count;
  size_t fields_capacity;
  TableQuoteSpan *quotes;
  size_t quote_count;
  size_t quotes_capacity;
  TableQuoteSpan *doubled_quotes;
  size_t doubled_quote_count;
  size_t doubled_quotes_capacity;
  TableLineEnding *line_endings;
  size_t line_ending_count;
  size_t line_endings_capacity;
} TableSourceTree;

typedef struct TableReader {
  void *context;
  /* peek returns OK with one byte, EOF at normal end, or IO_FAILURE. */
  TableStatus (*peek)(void *context, unsigned char *byte);
  /* consume advances only after a successful peek and may report IO_FAILURE. */
  TableStatus (*consume)(void *context, size_t count);
} TableReader;

typedef struct TableBytes {
  unsigned char *data;
  size_t length;
} TableBytes;

TableLimits table_default_limits(void);
TableOptions table_default_options(void);
const char *table_category_name(TableCategory category);
void table_error_clear(TableError *error);

/* Parse destinations must be initialized; failures leave them unchanged. */
void table_init(Table *table);
void table_destroy(Table *table);
TableStatus table_parse(const unsigned char *source, size_t length,
                        const TableOptions *options, Table *result,
                        TableError *error);
TableStatus table_parse_reader(const TableReader *reader,
                               const TableOptions *options, Table *result,
                               TableError *error);
TableStatus table_parse_file(const char *path, const TableOptions *options,
                             Table *result, TableError *error);
TableStatus table_parse_lossless(const unsigned char *source, size_t length,
                                 const TableOptions *options,
                                 TableSourceTree *result, TableError *error);
TableStatus table_parse_reader_lossless(const TableReader *reader,
                                        const TableOptions *options,
                                        TableSourceTree *result,
                                        TableError *error);
TableStatus table_parse_file_lossless(const char *path,
                                      const TableOptions *options,
                                      TableSourceTree *result,
                                      TableError *error);
void table_source_tree_init(TableSourceTree *tree);
void table_source_tree_destroy(TableSourceTree *tree);
TableStatus table_unmarshal(const unsigned char *source, size_t length,
                            const TableOptions *options, Table *destination,
                            TableError *error);

const char *table_mode_name(TableMode mode);
const char *table_ragged_name(TableRaggedPolicy policy);
size_t table_column_count(const Table *table);
size_t table_row_count(const Table *table);
/* Returned strings are borrowed until their owning Table is destroyed or
 * replaced. */
bool table_cell(const Table *table, size_t row, size_t column,
                const TableString **cell);
bool table_column_name(const Table *table, size_t column,
                       const TableString **name);
bool table_column_index(const Table *table, const unsigned char *name,
                        size_t length, size_t *column);
bool table_equal_content(const Table *left, const Table *right);
bool table_equal_format(const Table *left, const Table *right);
bool table_equal_policy(const Table *left, const Table *right);
bool table_equal_full(const Table *left, const Table *right);

TableStatus table_canonical_bytes(const Table *table, const TableLimits *limits,
                                  TableBytes *result, TableError *error);
TableStatus table_marshal(const Table *table, const TableOptions *options,
                          TableBytes *result, TableError *error);
void table_bytes_destroy(TableBytes *bytes);

bool table_source_identity_copy(const TableSourceTree *tree,
                                TableBytes *result);
bool table_source_record_span(const TableSourceTree *tree, size_t record,
                              TableSourceSpan *span);
bool table_source_field_span(const TableSourceTree *tree, size_t record,
                             size_t field, TableSourceSpan *span);
bool table_source_cell_span(const TableSourceTree *tree, size_t row,
                            size_t column, TableSourceSpan *span);
bool table_source_tree_has_bom(const TableSourceTree *tree);
size_t table_source_tree_length(const TableSourceTree *tree);
/* The Table view is borrowed for the lifetime of its SourceTree. */
const Table *table_source_tree_table(const TableSourceTree *tree);

#ifdef __cplusplus
}
#endif

#endif
