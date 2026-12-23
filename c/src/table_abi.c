#include "table_abi.h"
#include "table.h"

#include <stdlib.h>
#include <string.h>

enum {
  TABLE_ABI_HANDLE_TABLE = 1,
  TABLE_ABI_HANDLE_VIEW = 2,
  TABLE_ABI_HANDLE_TREE = 3
};

struct table_abi_table {
  uint32_t kind;
  Table value;
  const Table *view;
};

struct table_abi_source_tree {
  uint32_t kind;
  TableSourceTree value;
  table_abi_table view;
};

static const Table *native_table(const table_abi_table *table) {
  if (table == NULL ||
      (table->kind != TABLE_ABI_HANDLE_TABLE &&
       table->kind != TABLE_ABI_HANDLE_VIEW))
    return NULL;
  return table->kind == TABLE_ABI_HANDLE_TABLE ? &table->value : table->view;
}

static bool valid_limits(const table_abi_limits *limits) {
  return limits == NULL || limits->struct_size >= sizeof(*limits);
}

static bool convert_limits(const table_abi_limits *source, TableLimits *dest) {
  if (!valid_limits(source))
    return false;
  if (source == NULL) {
    *dest = table_default_limits();
    return true;
  }
  dest->max_input_bytes = source->max_input_bytes;
  dest->max_records = source->max_records;
  dest->max_data_rows = source->max_data_rows;
  dest->max_fields_per_record = source->max_fields_per_record;
  dest->max_total_fields = source->max_total_fields;
  dest->max_columns = source->max_columns;
  dest->max_header_bytes = source->max_header_bytes;
  dest->max_cell_bytes = source->max_cell_bytes;
  dest->max_total_cell_bytes = source->max_total_cell_bytes;
  dest->max_retained_source_bytes = source->max_retained_source_bytes;
  dest->max_syntax_metadata_units = source->max_syntax_metadata_units;
  dest->max_diagnostics = source->max_diagnostics;
  dest->max_diagnostic_bytes = source->max_diagnostic_bytes;
  dest->max_canonical_output_bytes = source->max_canonical_output_bytes;
  return true;
}

static bool convert_options(const table_abi_options *source,
                            TableOptions *dest) {
  if (source == NULL) {
    *dest = table_default_options();
    return true;
  }
  if (source->struct_size < sizeof(*source) ||
      (source->mode != TABLE_ABI_MODE_CSV &&
       source->mode != TABLE_ABI_MODE_TSV &&
       source->mode != TABLE_ABI_MODE_AUTO) ||
      (source->header != TABLE_ABI_HEADER_ABSENT &&
       source->header != TABLE_ABI_HEADER_PRESENT) ||
      (source->ragged != TABLE_ABI_RAGGED_ERROR &&
       source->ragged != TABLE_ABI_RAGGED_PAD_EMPTY &&
       source->ragged != TABLE_ABI_RAGGED_TRUNCATE) ||
      !convert_limits(&source->limits, &dest->limits))
    return false;
  dest->mode = (TableMode)source->mode;
  dest->header = (TableHeaderMode)source->header;
  dest->ragged = (TableRaggedPolicy)source->ragged;
  return true;
}

static void copy_error(table_abi_error *dest, const TableError *source) {
  uint32_t size;
  if (dest == NULL || dest->struct_size < sizeof(*dest))
    return;
  size = dest->struct_size;
  memset(dest, 0, sizeof(*dest));
  dest->struct_size = size;
  dest->category = (table_abi_category)source->category;
  dest->has_position = source->has_position;
  dest->position.struct_size = sizeof(dest->position);
  dest->position.byte_offset = source->position.byte_offset;
  dest->position.byte_length = source->position.byte_length;
  dest->position.line = source->position.line;
  dest->position.column = source->position.column;
  dest->has_record = source->has_record;
  dest->record = source->record;
  dest->has_field = source->has_field;
  dest->field = source->field;
  dest->has_limit = source->has_limit;
  dest->limit = source->limit;
  dest->has_widths = source->has_widths;
  dest->expected_width = source->expected_width;
  dest->actual_width = source->actual_width;
  dest->has_first_occurrence = source->has_first_occurrence;
  dest->first_occurrence.struct_size = sizeof(dest->first_occurrence);
  dest->first_occurrence.byte_offset = source->first_occurrence.byte_offset;
  dest->first_occurrence.byte_length = source->first_occurrence.byte_length;
  dest->first_occurrence.line = source->first_occurrence.line;
  dest->first_occurrence.column = source->first_occurrence.column;
  dest->has_expected_actual = source->has_expected_actual;
  dest->expected = source->expected;
  dest->actual = source->actual;
}

static table_abi_status parse_common(const unsigned char *source, size_t length,
                                    const char *path,
                                    const table_abi_options *options,
                                    void **result, table_abi_error *error,
                                    bool lossless) {
  TableOptions native_options;
  TableError native_error;
  TableStatus status;
  void *handle;
  if (result == NULL || (error != NULL && error->struct_size < sizeof(*error)))
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  *result = NULL;
  if (!convert_options(options, &native_options))
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  handle = calloc(1U, lossless ? sizeof(table_abi_source_tree)
                              : sizeof(table_abi_table));
  if (handle == NULL)
    return TABLE_ABI_STATUS_NO_MEMORY;
  table_error_clear(&native_error);
  if (lossless) {
    table_abi_source_tree *tree = handle;
    table_source_tree_init(&tree->value);
    status = path == NULL
                 ? table_parse_lossless(source, length, &native_options,
                                        &tree->value, &native_error)
                 : table_parse_file_lossless(path, &native_options, &tree->value,
                                             &native_error);
  } else {
    table_abi_table *table = handle;
    table_init(&table->value);
    status = path == NULL
                 ? table_parse(source, length, &native_options, &table->value,
                               &native_error)
                 : table_parse_file(path, &native_options, &table->value,
                                    &native_error);
  }
  if (status != TABLE_STATUS_OK) {
    if (error != NULL)
      copy_error(error, &native_error);
    if (lossless) {
      table_abi_source_tree *tree = handle;
      table_source_tree_destroy(&tree->value);
    } else {
      table_abi_table *table = handle;
      table_destroy(&table->value);
    }
    free(handle);
    return (table_abi_status)status;
  }
  if (lossless) {
    table_abi_source_tree *tree = handle;
    tree->kind = TABLE_ABI_HANDLE_TREE;
    tree->view.kind = TABLE_ABI_HANDLE_VIEW;
    tree->view.view = table_source_tree_table(&tree->value);
  } else {
    ((table_abi_table *)handle)->kind = TABLE_ABI_HANDLE_TABLE;
  }
  *result = handle;
  return TABLE_ABI_STATUS_OK;
}

uint32_t table_abi_version(void) {
  return ((uint32_t)TABLE_ABI_VERSION_MAJOR << 16U) |
         (uint32_t)TABLE_ABI_VERSION_MINOR;
}

uint64_t table_abi_features(void) {
  return TABLE_ABI_FEATURE_PARSE | TABLE_ABI_FEATURE_LOSSLESS |
         TABLE_ABI_FEATURE_ACCESS | TABLE_ABI_FEATURE_ENCODE |
         TABLE_ABI_FEATURE_SOURCE | TABLE_ABI_FEATURE_DEFAULTS |
         TABLE_ABI_FEATURE_UNMARSHAL | TABLE_ABI_FEATURE_NAMES |
         TABLE_ABI_FEATURE_RELEASE;
}

table_abi_status table_abi_default_limits(table_abi_limits *limits) {
  TableLimits value;
  if (limits == NULL || limits->struct_size < sizeof(*limits))
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  value = table_default_limits();
  limits->max_input_bytes = value.max_input_bytes;
  limits->max_records = value.max_records;
  limits->max_data_rows = value.max_data_rows;
  limits->max_fields_per_record = value.max_fields_per_record;
  limits->max_total_fields = value.max_total_fields;
  limits->max_columns = value.max_columns;
  limits->max_header_bytes = value.max_header_bytes;
  limits->max_cell_bytes = value.max_cell_bytes;
  limits->max_total_cell_bytes = value.max_total_cell_bytes;
  limits->max_retained_source_bytes = value.max_retained_source_bytes;
  limits->max_syntax_metadata_units = value.max_syntax_metadata_units;
  limits->max_diagnostics = value.max_diagnostics;
  limits->max_diagnostic_bytes = value.max_diagnostic_bytes;
  limits->max_canonical_output_bytes = value.max_canonical_output_bytes;
  return TABLE_ABI_STATUS_OK;
}

table_abi_status table_abi_default_options(table_abi_options *options) {
  TableOptions value;
  if (options == NULL || options->struct_size < sizeof(*options))
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  value = table_default_options();
  options->mode = value.mode;
  options->header = value.header;
  options->ragged = value.ragged;
  options->limits.struct_size = sizeof(options->limits);
  table_abi_default_limits(&options->limits);
  return TABLE_ABI_STATUS_OK;
}

table_abi_status table_abi_parse(const unsigned char *source, size_t length,
                                 const table_abi_options *options,
                                 table_abi_table **result,
                                 table_abi_error *error) {
  void *handle = NULL;
  if (result == NULL)
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  *result = NULL;
  table_abi_status status =
      parse_common(source, length, NULL, options, &handle, error, false);
  if (status == TABLE_ABI_STATUS_OK)
    *result = handle;
  return status;
}

table_abi_status table_abi_parse_file(const char *path,
                                      const table_abi_options *options,
                                      table_abi_table **result,
                                      table_abi_error *error) {
  if (result == NULL || path == NULL)
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  *result = NULL;
  {
    void *handle = NULL;
    table_abi_status status =
        parse_common(NULL, 0U, path, options, &handle, error, false);
    if (status == TABLE_ABI_STATUS_OK)
      *result = handle;
    return status;
  }
}

table_abi_status table_abi_parse_lossless(
    const unsigned char *source, size_t length,
    const table_abi_options *options, table_abi_source_tree **result,
    table_abi_error *error) {
  if (result == NULL)
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  *result = NULL;
  {
    void *handle = NULL;
    table_abi_status status =
        parse_common(source, length, NULL, options, &handle, error, true);
    if (status == TABLE_ABI_STATUS_OK)
      *result = handle;
    return status;
  }
}

table_abi_status table_abi_parse_file_lossless(
    const char *path, const table_abi_options *options,
    table_abi_source_tree **result, table_abi_error *error) {
  if (result == NULL || path == NULL)
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  *result = NULL;
  {
    void *handle = NULL;
    table_abi_status status =
        parse_common(NULL, 0U, path, options, &handle, error, true);
    if (status == TABLE_ABI_STATUS_OK)
      *result = handle;
    return status;
  }
}

table_abi_status table_abi_unmarshal(const unsigned char *source, size_t length,
                                     const table_abi_options *options,
                                     table_abi_table *destination,
                                     table_abi_error *error) {
  TableOptions native_options;
  TableError native_error;
  Table temporary;
  TableStatus status;
  if (destination == NULL || destination->kind != TABLE_ABI_HANDLE_TABLE ||
      (error != NULL && error->struct_size < sizeof(*error)) ||
      !convert_options(options, &native_options))
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  table_init(&temporary);
  table_error_clear(&native_error);
  status = table_unmarshal(source, length, &native_options, &temporary,
                           &native_error);
  if (status != TABLE_STATUS_OK) {
    table_destroy(&temporary);
    if (error != NULL)
      copy_error(error, &native_error);
    return (table_abi_status)status;
  }
  table_destroy(&destination->value);
  destination->value = temporary;
  return TABLE_ABI_STATUS_OK;
}

size_t table_abi_column_count(const table_abi_table *table) {
  const Table *value = native_table(table);
  return value == NULL ? 0U : table_column_count(value);
}
size_t table_abi_row_count(const table_abi_table *table) {
  const Table *value = native_table(table);
  return value == NULL ? 0U : table_row_count(value);
}
bool table_abi_cell(const table_abi_table *table, size_t row, size_t column,
                    const unsigned char **data, size_t *length) {
  const TableString *cell;
  if (native_table(table) == NULL || data == NULL || length == NULL ||
      !table_cell(native_table(table), row, column, &cell))
    return false;
  *data = cell->data;
  *length = cell->length;
  return true;
}
bool table_abi_column_name(const table_abi_table *table, size_t column,
                           const unsigned char **data, size_t *length) {
  const TableString *name;
  if (native_table(table) == NULL || data == NULL || length == NULL ||
      !table_column_name(native_table(table), column, &name))
    return false;
  *data = name->data;
  *length = name->length;
  return true;
}
bool table_abi_column_index(const table_abi_table *table,
                            const unsigned char *name, size_t length,
                            size_t *column) {
  return native_table(table) != NULL &&
         table_column_index(native_table(table), name, length, column);
}

static table_abi_status bytes_result(TableStatus status, TableBytes *native,
                                     table_abi_bytes *result,
                                     table_abi_error *error,
                                     const TableError *native_error) {
  if (status != TABLE_STATUS_OK) {
    table_bytes_destroy(native);
    if (error != NULL)
      copy_error(error, native_error);
    return (table_abi_status)status;
  }
  result->data = native->data;
  result->length = native->length;
  native->data = NULL;
  native->length = 0U;
  return TABLE_ABI_STATUS_OK;
}

table_abi_status table_abi_canonical_bytes(const table_abi_table *table,
                                           const table_abi_limits *limits,
                                           table_abi_bytes *result,
                                           table_abi_error *error) {
  TableLimits native_limits;
  TableBytes bytes = {NULL, 0U};
  TableError native_error;
  TableStatus status;
  if (result == NULL || result->struct_size < sizeof(*result) ||
      (error != NULL && error->struct_size < sizeof(*error)) ||
      !convert_limits(limits, &native_limits))
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  result->data = NULL;
  result->length = 0U;
  if (native_table(table) == NULL)
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  table_error_clear(&native_error);
  status = table_canonical_bytes(native_table(table), &native_limits, &bytes,
                                 &native_error);
  return bytes_result(status, &bytes, result, error, &native_error);
}

table_abi_status table_abi_marshal(const table_abi_table *table,
                                   const table_abi_options *options,
                                   table_abi_bytes *result,
                                   table_abi_error *error) {
  TableOptions native_options;
  TableBytes bytes = {NULL, 0U};
  TableError native_error;
  TableStatus status;
  if (result == NULL || result->struct_size < sizeof(*result) ||
      (error != NULL && error->struct_size < sizeof(*error)) ||
      native_table(table) == NULL || !convert_options(options, &native_options))
    return TABLE_ABI_STATUS_INVALID_ARGUMENT;
  result->data = NULL;
  result->length = 0U;
  table_error_clear(&native_error);
  status = table_marshal(native_table(table), &native_options, &bytes,
                         &native_error);
  return bytes_result(status, &bytes, result, error, &native_error);
}

bool table_abi_source_identity_copy(const table_abi_source_tree *tree,
                                    table_abi_bytes *result) {
  TableBytes bytes = {NULL, 0U};
  if (tree == NULL || tree->kind != TABLE_ABI_HANDLE_TREE || result == NULL ||
      result->struct_size < sizeof(*result))
    return false;
  result->data = NULL;
  result->length = 0U;
  if (!table_source_identity_copy(&tree->value, &bytes))
    return false;
  result->data = bytes.data;
  result->length = bytes.length;
  return true;
}

static void copy_span(table_abi_source_span *dest,
                      const TableSourceSpan *source) {
  uint32_t size = dest->struct_size;
  dest->byte_offset = source->byte_offset;
  dest->byte_length = source->byte_length;
  dest->struct_size = size;
}

bool table_abi_source_record_span(const table_abi_source_tree *tree,
                                  size_t record, table_abi_source_span *span) {
  TableSourceSpan native;
  if (tree == NULL || tree->kind != TABLE_ABI_HANDLE_TREE || span == NULL ||
      span->struct_size < sizeof(*span) ||
      !table_source_record_span(&tree->value, record, &native))
    return false;
  copy_span(span, &native);
  return true;
}

bool table_abi_source_field_span(const table_abi_source_tree *tree,
                                 size_t record, size_t field,
                                 table_abi_source_span *span) {
  TableSourceSpan native;
  if (tree == NULL || tree->kind != TABLE_ABI_HANDLE_TREE || span == NULL ||
      span->struct_size < sizeof(*span) ||
      !table_source_field_span(&tree->value, record, field, &native))
    return false;
  copy_span(span, &native);
  return true;
}

bool table_abi_source_cell_span(const table_abi_source_tree *tree, size_t row,
                                size_t column, table_abi_source_span *span) {
  TableSourceSpan native;
  if (tree == NULL || tree->kind != TABLE_ABI_HANDLE_TREE || span == NULL ||
      span->struct_size < sizeof(*span) ||
      !table_source_cell_span(&tree->value, row, column, &native))
    return false;
  copy_span(span, &native);
  return true;
}

bool table_abi_source_tree_has_bom(const table_abi_source_tree *tree) {
  return tree != NULL && tree->kind == TABLE_ABI_HANDLE_TREE &&
         table_source_tree_has_bom(&tree->value);
}
size_t table_abi_source_tree_length(const table_abi_source_tree *tree) {
  return tree == NULL || tree->kind != TABLE_ABI_HANDLE_TREE
             ? 0U
             : table_source_tree_length(&tree->value);
}
const table_abi_table *table_abi_source_tree_table(
    const table_abi_source_tree *tree) {
  return tree == NULL || tree->kind != TABLE_ABI_HANDLE_TREE ? NULL
                                                              : &tree->view;
}

const char *table_abi_category_name(table_abi_category category) {
  return table_category_name((TableCategory)category);
}
const char *table_abi_mode_name(table_abi_mode mode) {
  if (mode != TABLE_ABI_MODE_CSV && mode != TABLE_ABI_MODE_TSV &&
      mode != TABLE_ABI_MODE_AUTO)
    return NULL;
  return table_mode_name((TableMode)mode);
}
const char *table_abi_ragged_name(table_abi_ragged_policy policy) {
  if (policy < TABLE_ABI_RAGGED_ERROR || policy > TABLE_ABI_RAGGED_TRUNCATE)
    return NULL;
  return table_ragged_name((TableRaggedPolicy)policy);
}

void table_abi_table_destroy(table_abi_table **table) {
  if (table == NULL || *table == NULL ||
      (*table)->kind != TABLE_ABI_HANDLE_TABLE)
    return;
  table_destroy(&(*table)->value);
  free(*table);
  *table = NULL;
}

void table_abi_source_tree_destroy(table_abi_source_tree **tree) {
  if (tree == NULL || *tree == NULL ||
      (*tree)->kind != TABLE_ABI_HANDLE_TREE)
    return;
  table_source_tree_destroy(&(*tree)->value);
  free(*tree);
  *tree = NULL;
}

void table_abi_bytes_destroy(table_abi_bytes *bytes) {
  if (bytes == NULL || bytes->struct_size < sizeof(*bytes))
    return;
  free(bytes->data);
  bytes->data = NULL;
  bytes->length = 0U;
}

void table_abi_error_clear(table_abi_error *error) {
  uint32_t size;
  if (error == NULL)
    return;
  size = error->struct_size;
  if (size < sizeof(*error))
    return;
  memset(error, 0, sizeof(*error));
  error->struct_size = size;
}

