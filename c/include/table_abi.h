#ifndef TABLE_C_TABLE_ABI_H
#define TABLE_C_TABLE_ABI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#if defined(TABLE_ABI_BUILD)
#define TABLE_ABI_API __declspec(dllexport)
#else
#define TABLE_ABI_API __declspec(dllimport)
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define TABLE_ABI_API __attribute__((visibility("default")))
#else
#define TABLE_ABI_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define TABLE_ABI_VERSION_MAJOR 1
#define TABLE_ABI_VERSION_MINOR 0

/* Consumers test advertised feature bits and ignore unknown bits. */
#define TABLE_ABI_FEATURE_PARSE (UINT64_C(1) << 0)
#define TABLE_ABI_FEATURE_LOSSLESS (UINT64_C(1) << 1)
#define TABLE_ABI_FEATURE_ACCESS (UINT64_C(1) << 2)
#define TABLE_ABI_FEATURE_ENCODE (UINT64_C(1) << 3)
#define TABLE_ABI_FEATURE_SOURCE (UINT64_C(1) << 4)
#define TABLE_ABI_FEATURE_DEFAULTS (UINT64_C(1) << 5)
#define TABLE_ABI_FEATURE_UNMARSHAL (UINT64_C(1) << 6)
#define TABLE_ABI_FEATURE_NAMES (UINT64_C(1) << 7)
#define TABLE_ABI_FEATURE_RELEASE (UINT64_C(1) << 8)

typedef struct table_abi_table table_abi_table;
typedef struct table_abi_source_tree table_abi_source_tree;

typedef int32_t table_abi_status;
enum {
  TABLE_ABI_STATUS_OK = 0,
  TABLE_ABI_STATUS_INVALID_ARGUMENT = 1,
  TABLE_ABI_STATUS_ERROR = 2,
  TABLE_ABI_STATUS_NO_MEMORY = 3,
  TABLE_ABI_STATUS_IO_FAILURE = 4,
  TABLE_ABI_STATUS_EOF = 5
};

typedef int32_t table_abi_category;
enum {
  TABLE_ABI_CATEGORY_NONE = 0,
  TABLE_ABI_CATEGORY_INVALID_UTF8 = 1,
  TABLE_ABI_CATEGORY_INVALID_MODE = 2,
  TABLE_ABI_CATEGORY_UNEXPECTED_TOKEN = 3,
  TABLE_ABI_CATEGORY_INVALID_QUOTE = 4,
  TABLE_ABI_CATEGORY_UNTERMINATED_QUOTED_FIELD = 5,
  TABLE_ABI_CATEGORY_INVALID_CONTROL = 6,
  TABLE_ABI_CATEGORY_INVALID_RECORD = 7,
  TABLE_ABI_CATEGORY_INVALID_HEADER = 8,
  TABLE_ABI_CATEGORY_DUPLICATE_COLUMN = 9,
  TABLE_ABI_CATEGORY_INVALID_ROW_WIDTH = 10,
  TABLE_ABI_CATEGORY_RESOURCE_LIMIT = 11,
  TABLE_ABI_CATEGORY_UNSUPPORTED_REPRESENTATION = 12,
  TABLE_ABI_CATEGORY_IO_FAILURE = 13,
  TABLE_ABI_CATEGORY_OUTPUT_FAILURE = 14
};

typedef int32_t table_abi_mode;
enum {
  TABLE_ABI_MODE_CSV = 0,
  TABLE_ABI_MODE_TSV = 1,
  TABLE_ABI_MODE_AUTO = 2
};
typedef int32_t table_abi_header_mode;
enum { TABLE_ABI_HEADER_ABSENT = 0, TABLE_ABI_HEADER_PRESENT = 1 };
typedef int32_t table_abi_ragged_policy;
enum {
  TABLE_ABI_RAGGED_ERROR = 0,
  TABLE_ABI_RAGGED_PAD_EMPTY = 1,
  TABLE_ABI_RAGGED_TRUNCATE = 2
};

typedef struct table_abi_limits {
  /* Set to sizeof(table_abi_limits) before passing to the provider. */
  uint32_t struct_size;
  int64_t max_input_bytes, max_records, max_data_rows, max_fields_per_record;
  int64_t max_total_fields, max_columns, max_header_bytes, max_cell_bytes;
  int64_t max_total_cell_bytes, max_retained_source_bytes;
  int64_t max_syntax_metadata_units, max_diagnostics, max_diagnostic_bytes;
  int64_t max_canonical_output_bytes;
} table_abi_limits;

typedef struct table_abi_options {
  /* Set both this and limits.struct_size before passing to the provider. */
  uint32_t struct_size;
  table_abi_mode mode;
  table_abi_header_mode header;
  table_abi_ragged_policy ragged;
  table_abi_limits limits;
} table_abi_options;

typedef struct table_abi_position {
  /* Provider-owned output value; set struct_size before using as output. */
  uint32_t struct_size;
  uint64_t byte_offset, byte_length, line, column;
} table_abi_position;

typedef struct table_abi_source_span {
  /* Set struct_size before using as output. */
  uint32_t struct_size;
  uint64_t byte_offset, byte_length;
} table_abi_source_span;

typedef struct table_abi_error {
  /* Set struct_size before passing; string members are borrowed until the next
   * call using this error value. */
  uint32_t struct_size;
  table_abi_category category;
  bool has_position;
  table_abi_position position;
  bool has_record;
  uint64_t record;
  bool has_field;
  uint64_t field;
  bool has_limit;
  const char *limit;
  bool has_widths;
  uint64_t expected_width, actual_width;
  bool has_first_occurrence;
  table_abi_position first_occurrence;
  bool has_expected_actual;
  const char *expected;
  const char *actual;
} table_abi_error;

typedef struct table_abi_bytes {
  /* Set struct_size before output calls; returned storage is caller-owned. */
  uint32_t struct_size;
  unsigned char *data;
  size_t length;
} table_abi_bytes;

TABLE_ABI_API uint32_t table_abi_version(void);
TABLE_ABI_API uint64_t table_abi_features(void);
TABLE_ABI_API table_abi_status
table_abi_default_options(table_abi_options *options);
TABLE_ABI_API table_abi_status
table_abi_default_limits(table_abi_limits *limits);
TABLE_ABI_API table_abi_status table_abi_parse(
    const unsigned char *source, size_t length,
    const table_abi_options *options, table_abi_table **result,
    table_abi_error *error);
TABLE_ABI_API table_abi_status table_abi_parse_file(
    const char *path, const table_abi_options *options,
    table_abi_table **result, table_abi_error *error);
TABLE_ABI_API table_abi_status table_abi_parse_lossless(
    const unsigned char *source, size_t length,
    const table_abi_options *options, table_abi_source_tree **result,
    table_abi_error *error);
TABLE_ABI_API table_abi_status table_abi_parse_file_lossless(
    const char *path, const table_abi_options *options,
    table_abi_source_tree **result, table_abi_error *error);
TABLE_ABI_API table_abi_status table_abi_unmarshal(
    const unsigned char *source, size_t length,
    const table_abi_options *options, table_abi_table *destination,
    table_abi_error *error);
TABLE_ABI_API size_t table_abi_column_count(const table_abi_table *table);
TABLE_ABI_API size_t table_abi_row_count(const table_abi_table *table);
/* Empty strings may be returned as data == NULL, length == 0. */
TABLE_ABI_API bool table_abi_cell(
    const table_abi_table *table, size_t row, size_t column,
    const unsigned char **data, size_t *length);
TABLE_ABI_API bool table_abi_column_name(
    const table_abi_table *table, size_t column,
    const unsigned char **data, size_t *length);
TABLE_ABI_API bool table_abi_column_index(
    const table_abi_table *table, const unsigned char *name, size_t length,
    size_t *column);
TABLE_ABI_API table_abi_status table_abi_canonical_bytes(
    const table_abi_table *table, const table_abi_limits *limits,
    table_abi_bytes *result, table_abi_error *error);
TABLE_ABI_API table_abi_status table_abi_marshal(
    const table_abi_table *table, const table_abi_options *options,
    table_abi_bytes *result, table_abi_error *error);
TABLE_ABI_API bool table_abi_source_identity_copy(
    const table_abi_source_tree *tree, table_abi_bytes *result);
TABLE_ABI_API bool table_abi_source_record_span(
    const table_abi_source_tree *tree, size_t record,
    table_abi_source_span *span);
TABLE_ABI_API bool table_abi_source_field_span(
    const table_abi_source_tree *tree, size_t record, size_t field,
    table_abi_source_span *span);
TABLE_ABI_API bool table_abi_source_cell_span(
    const table_abi_source_tree *tree, size_t row, size_t column,
    table_abi_source_span *span);
TABLE_ABI_API bool
table_abi_source_tree_has_bom(const table_abi_source_tree *tree);
TABLE_ABI_API size_t
table_abi_source_tree_length(const table_abi_source_tree *tree);
/* The returned view is borrowed and must not be destroyed or unmarshaled into. */
TABLE_ABI_API const table_abi_table *table_abi_source_tree_table(
    const table_abi_source_tree *tree);
TABLE_ABI_API const char *
table_abi_category_name(table_abi_category category);
TABLE_ABI_API const char *table_abi_mode_name(table_abi_mode mode);
TABLE_ABI_API const char *
table_abi_ragged_name(table_abi_ragged_policy policy);
TABLE_ABI_API void table_abi_table_destroy(table_abi_table **table);
TABLE_ABI_API void table_abi_source_tree_destroy(table_abi_source_tree **tree);
TABLE_ABI_API void table_abi_bytes_destroy(table_abi_bytes *bytes);
TABLE_ABI_API void table_abi_error_clear(table_abi_error *error);

#ifdef __cplusplus
}
#endif
#endif
