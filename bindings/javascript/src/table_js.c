#include "table_js.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  table_abi_table *table;
  table_abi_source_tree *tree;
  int kind;
  int released;
} js_handle;

static napi_value undefined_value(napi_env env) {
  napi_value value;
  napi_get_undefined(env, &value);
  return value;
}

static void set_string(napi_env env, napi_value object, const char *key,
                       const char *value) {
  napi_value text;
  napi_create_string_utf8(env, value, NAPI_AUTO_LENGTH, &text);
  napi_set_named_property(env, object, key, text);
}

static napi_value make_bigint(napi_env env, uint64_t value) {
  napi_value result;
  napi_create_bigint_uint64(env, value, &result);
  return result;
}

static napi_value make_bytes(napi_env env, const unsigned char *data,
                             size_t length) {
  napi_value result;
  void *copy = NULL;
  if (napi_create_arraybuffer(env, length, &copy, &result) != napi_ok)
    return NULL;
  if (length != 0 && data != NULL)
    memcpy(copy, data, length);
  napi_value view;
  if (napi_create_typedarray(env, napi_uint8_array, length, result, 0, &view) !=
      napi_ok)
    return NULL;
  return view;
}

static const char *status_name(table_abi_status status) {
  switch (status) {
  case TABLE_ABI_STATUS_OK: return "TABLE_ABI_STATUS_OK";
  case TABLE_ABI_STATUS_INVALID_ARGUMENT: return "TABLE_ABI_STATUS_INVALID_ARGUMENT";
  case TABLE_ABI_STATUS_ERROR: return "TABLE_ABI_STATUS_ERROR";
  case TABLE_ABI_STATUS_NO_MEMORY: return "TABLE_ABI_STATUS_NO_MEMORY";
  case TABLE_ABI_STATUS_IO_FAILURE: return "TABLE_ABI_STATUS_IO_FAILURE";
  case TABLE_ABI_STATUS_EOF: return "TABLE_ABI_STATUS_EOF";
  default: return "TABLE_ABI_STATUS_UNKNOWN";
  }
}

static const char *category_name(table_abi_category category) {
  const char *name = table_abi_category_name(category);
  return name == NULL ? "" : name;
}

static void error_details(napi_env env, napi_value error,
                          table_abi_error *detail) {
  napi_value value;
  if (detail->has_position) {
    napi_create_object(env, &value);
    napi_set_named_property(env, value, "byteOffset",
                            make_bigint(env, detail->position.byte_offset));
    napi_set_named_property(env, value, "byteLength",
                            make_bigint(env, detail->position.byte_length));
    napi_set_named_property(env, value, "line",
                            make_bigint(env, detail->position.line));
    napi_set_named_property(env, value, "column",
                            make_bigint(env, detail->position.column));
    napi_set_named_property(env, error, "position", value);
  }
  if (detail->has_record)
    napi_set_named_property(env, error, "record",
                            make_bigint(env, detail->record));
  if (detail->has_field)
    napi_set_named_property(env, error, "field", make_bigint(env, detail->field));
  if (detail->has_limit)
    set_string(env, error, "limit", detail->limit);
  if (detail->has_widths) {
    napi_set_named_property(env, error, "expectedWidth",
                            make_bigint(env, detail->expected_width));
    napi_set_named_property(env, error, "actualWidth",
                            make_bigint(env, detail->actual_width));
  }
  if (detail->has_first_occurrence) {
    napi_create_object(env, &value);
    napi_set_named_property(env, value, "byteOffset",
                            make_bigint(env, detail->first_occurrence.byte_offset));
    napi_set_named_property(env, value, "byteLength",
                            make_bigint(env, detail->first_occurrence.byte_length));
    napi_set_named_property(env, value, "line",
                            make_bigint(env, detail->first_occurrence.line));
    napi_set_named_property(env, value, "column",
                            make_bigint(env, detail->first_occurrence.column));
    napi_set_named_property(env, error, "firstOccurrence", value);
  }
  if (detail->has_expected_actual) {
    if (detail->expected != NULL)
      set_string(env, error, "expected", detail->expected);
    if (detail->actual != NULL)
      set_string(env, error, "actual", detail->actual);
  }
}

static napi_value throw_status(napi_env env, table_abi_status status,
                               table_abi_error *detail) {
  char message[256];
  snprintf(message, sizeof(message), "%s: %s", status_name(status),
           detail == NULL ? "" : category_name(detail->category));
  napi_value text, error;
  napi_create_string_utf8(env, message, NAPI_AUTO_LENGTH, &text);
  napi_create_error(env, NULL, text, &error);
  set_string(env, error, "status", status_name(status));
  set_string(env, error, "category",
             detail == NULL ? "" : category_name(detail->category));
  if (detail != NULL)
    error_details(env, error, detail);
  napi_throw(env, error);
  if (detail != NULL)
    table_abi_error_clear(detail);
  return NULL;
}

static napi_value throw_argument(napi_env env, const char *message) {
  napi_throw_type_error(env, NULL, message);
  return NULL;
}

static napi_value throw_closed(napi_env env) {
  napi_throw_error(env, NULL, "Table handle is closed");
  return NULL;
}

static void finalize_handle(napi_env env, void *data, void *hint) {
  (void)env;
  (void)hint;
  js_handle *handle = data;
  if (handle == NULL)
    return;
  if (!handle->released) {
    if (handle->tree != NULL)
      table_abi_source_tree_destroy(&handle->tree);
    else if (handle->kind == 1 && handle->table != NULL)
      table_abi_table_destroy(&handle->table);
  }
  free(handle);
}

static napi_value wrap_handle(napi_env env, js_handle *handle) {
  napi_value external;
  if (napi_create_external(env, handle, finalize_handle, NULL, &external) !=
      napi_ok) {
    finalize_handle(env, handle, NULL);
    return NULL;
  }
  return external;
}

static js_handle *get_handle(napi_env env, napi_value value, int kind) {
  js_handle *handle = NULL;
  if (napi_get_value_external(env, value, (void **)&handle) != napi_ok ||
      handle == NULL || handle->released || handle->kind != kind)
    return NULL;
  return handle;
}

static js_handle *get_table_handle(napi_env env, napi_value value) {
  js_handle *handle = NULL;
  if (napi_get_value_external(env, value, (void **)&handle) != napi_ok ||
      handle == NULL || handle->released ||
      (handle->kind != 1 && handle->kind != 2 && handle->kind != 3))
    return NULL;
  return handle;
}

static int get_args(napi_env env, napi_callback_info info, size_t *argc,
                    napi_value *argv, napi_value *self) {
  return napi_get_cb_info(env, info, argc, argv, self, NULL) == napi_ok;
}

static int get_property(napi_env env, napi_value object, const char *name,
                        napi_value *value) {
  bool has = false;
  if (napi_has_named_property(env, object, name, &has) != napi_ok || !has)
    return 0;
  return napi_get_named_property(env, object, name, value) == napi_ok;
}

static int is_nullish(napi_env env, napi_value value) {
  napi_valuetype type;
  if (value == NULL || napi_typeof(env, value, &type) != napi_ok)
    return value == NULL;
  if (type == napi_undefined)
    return 1;
  if (type != napi_object)
    return 0;
  napi_value null_value;
  bool equal = false;
  return napi_get_null(env, &null_value) == napi_ok &&
         napi_strict_equals(env, value, null_value, &equal) == napi_ok && equal;
}

static int get_utf8(napi_env env, napi_value value, char **out) {
  size_t size = 0;
  if (napi_get_value_string_utf8(env, value, NULL, 0, &size) != napi_ok)
    return 0;
  char *buffer = malloc(size + 1);
  if (buffer == NULL)
    return 0;
  if (napi_get_value_string_utf8(env, value, buffer, size + 1, &size) != napi_ok) {
    free(buffer);
    return 0;
  }
  if (strlen(buffer) != size) {
    free(buffer);
    return 0;
  }
  *out = buffer;
  return 1;
}

static int set_enum(napi_env env, napi_value object, const char *key,
                    const char *a, int av, const char *b, int bv,
                    const char *c, int cv, int *target) {
  napi_value value;
  if (!get_property(env, object, key, &value))
    return 1;
  char *text = NULL;
  if (!get_utf8(env, value, &text))
    return 0;
  if (strcmp(text, a) == 0)
    *target = av;
  else if (b != NULL && strcmp(text, b) == 0)
    *target = bv;
  else if (c != NULL && strcmp(text, c) == 0)
    *target = cv;
  else {
    free(text);
    return 0;
  }
  free(text);
  return 1;
}

static int set_limit(napi_env env, napi_value object, const char *key,
                     int64_t *target) {
  napi_value value;
  if (!get_property(env, object, key, &value))
    return 1;
  napi_valuetype type;
  if (napi_typeof(env, value, &type) != napi_ok)
    return 0;
  if (type == napi_bigint) {
    bool lossless = false;
    return napi_get_value_bigint_int64(env, value, target, &lossless) == napi_ok &&
           lossless;
  }
  double number;
  if (type != napi_number || napi_get_value_double(env, value, &number) != napi_ok ||
      number < -9007199254740991.0 || number > 9007199254740991.0 ||
      number != (double)(int64_t)number)
    return 0;
  *target = (int64_t)number;
  return 1;
}

static int options_from_js(napi_env env, napi_value value,
                           table_abi_options *options) {
  options->struct_size = sizeof(*options);
  options->limits.struct_size = sizeof(options->limits);
  if (table_abi_default_options(options) != TABLE_ABI_STATUS_OK)
    return 0;
  if (is_nullish(env, value))
    return 1;
  if (!set_enum(env, value, "mode", "csv", TABLE_ABI_MODE_CSV, "tsv",
                TABLE_ABI_MODE_TSV, "auto", TABLE_ABI_MODE_AUTO,
                &options->mode) ||
      !set_enum(env, value, "header", "absent", TABLE_ABI_HEADER_ABSENT,
                "present", TABLE_ABI_HEADER_PRESENT, NULL, 0,
                &options->header) ||
      !set_enum(env, value, "ragged", "error", TABLE_ABI_RAGGED_ERROR,
                "pad-empty", TABLE_ABI_RAGGED_PAD_EMPTY, "truncate",
                TABLE_ABI_RAGGED_TRUNCATE, &options->ragged))
    return 0;
  napi_value limits;
  if (!get_property(env, value, "limits", &limits))
    return 1;
  if (is_nullish(env, limits))
    return 1;
  int64_t *targets[] = {
      &options->limits.max_input_bytes, &options->limits.max_records,
      &options->limits.max_data_rows, &options->limits.max_fields_per_record,
      &options->limits.max_total_fields, &options->limits.max_columns,
      &options->limits.max_header_bytes, &options->limits.max_cell_bytes,
      &options->limits.max_total_cell_bytes,
      &options->limits.max_retained_source_bytes,
      &options->limits.max_syntax_metadata_units,
      &options->limits.max_diagnostics, &options->limits.max_diagnostic_bytes,
      &options->limits.max_canonical_output_bytes};
  const char *names[] = {
      "maxInputBytes", "maxRecords", "maxDataRows", "maxFieldsPerRecord",
      "maxTotalFields", "maxColumns", "maxHeaderBytes", "maxCellBytes",
      "maxTotalCellBytes", "maxRetainedSourceBytes",
      "maxSyntaxMetadataUnits", "maxDiagnostics", "maxDiagnosticBytes",
      "maxCanonicalOutputBytes"};
  for (size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); ++i)
    if (!set_limit(env, limits, names[i], targets[i]))
      return 0;
  return 1;
}

static int get_index(napi_env env, napi_value value, size_t *index) {
  napi_valuetype type;
  if (napi_typeof(env, value, &type) != napi_ok)
    return 0;
  if (type == napi_bigint) {
    uint64_t n;
    bool lossless = false;
    if (napi_get_value_bigint_uint64(env, value, &n, &lossless) != napi_ok ||
        !lossless)
      return 0;
#if SIZE_MAX < UINT64_MAX
    if (n > SIZE_MAX)
      return 0;
#endif
    *index = (size_t)n;
    return 1;
  }
  double n;
  if (type != napi_number || napi_get_value_double(env, value, &n) != napi_ok ||
      n < 0 || n > (double)SIZE_MAX || n > 9007199254740991.0 ||
      n != (double)(size_t)n)
    return 0;
  *index = (size_t)n;
  return 1;
}

static int get_bytes(napi_env env, napi_value value,
                     const unsigned char **data, size_t *length) {
  bool is_buffer = false;
  if (napi_is_buffer(env, value, &is_buffer) == napi_ok && is_buffer) {
    void *buffer;
    return napi_get_buffer_info(env, value, &buffer, length) == napi_ok
               ? (*data = buffer, 1)
               : 0;
  }
  napi_typedarray_type type;
  size_t count;
  void *buffer;
  napi_value arraybuffer;
  size_t offset;
  if (napi_get_typedarray_info(env, value, &type, &count, &buffer, &arraybuffer,
                               &offset) != napi_ok ||
      type != napi_uint8_array)
    return 0;
  *data = buffer;
  *length = count;
  return 1;
}

static napi_value parse_common(napi_env env, napi_value source,
                               napi_value opts_value, int is_file,
                               int lossless) {
  table_abi_options options = {
      .struct_size = sizeof(options),
      .limits.struct_size = sizeof(options.limits),
  };
  if (!options_from_js(env, opts_value, &options))
    return throw_argument(env, "Invalid options or 64-bit limit value");
  table_abi_error error = {.struct_size = sizeof(error)};
  js_handle *handle = calloc(1, sizeof(*handle));
  if (handle == NULL)
    return throw_argument(env, "Unable to allocate table handle");
  table_abi_status status;
  if (is_file) {
    char *path = NULL;
    if (!get_utf8(env, source, &path)) {
      free(handle);
      return throw_argument(env, "File path must be a string");
    }
    if (lossless) {
      handle->kind = 2;
      status = table_abi_parse_file_lossless(path, &options, &handle->tree,
                                             &error);
    } else {
      handle->kind = 1;
      status = table_abi_parse_file(path, &options, &handle->table, &error);
    }
    free(path);
  } else {
    const unsigned char *data;
    size_t length;
    if (!get_bytes(env, source, &data, &length)) {
      free(handle);
      return throw_argument(env, "Source must be a Uint8Array");
    }
    if (lossless) {
      handle->kind = 2;
      status = table_abi_parse_lossless(data, length, &options, &handle->tree,
                                        &error);
    } else {
      handle->kind = 1;
      status = table_abi_parse(data, length, &options, &handle->table, &error);
    }
  }
  if (status != TABLE_ABI_STATUS_OK) {
    free(handle);
    return throw_status(env, status, &error);
  }
  napi_value wrapped = wrap_handle(env, handle);
  table_abi_error_clear(&error);
  return wrapped;
}

napi_value table_js_abi_version(napi_env env, napi_callback_info info) {
  (void)info;
  napi_value value;
  napi_create_string_utf8(env, "1.0", NAPI_AUTO_LENGTH, &value);
  return value;
}

napi_value table_js_roundtrip_bigint(napi_env env, napi_callback_info info) {
  size_t argc = 1, words = 1;
  napi_value argv[1], result;
  int sign = 0;
  uint64_t word = 0;
  if (!get_args(env, info, &argc, argv, NULL) || argc != 1 ||
      napi_get_value_bigint_words(env, argv[0], &sign, &words, &word) != napi_ok ||
      words > 1)
    return throw_argument(env, "Expected a BigInt in the signed or unsigned 64-bit range");
  if (sign != 0 && word > (UINT64_C(1) << 63))
    return throw_argument(env, "BigInt is outside the 64-bit range");
  if (napi_create_bigint_words(env, sign, words, &word, &result) != napi_ok)
    return throw_argument(env, "Unable to preserve BigInt value");
  return result;
}

napi_value table_js_constants(napi_env env, napi_callback_info info) {
  (void)info;
  napi_value result, statuses, categories, modes, headers, ragged;
  napi_create_object(env, &result);
  napi_create_object(env, &statuses);
  napi_create_object(env, &categories);
  napi_create_object(env, &modes);
  napi_create_object(env, &headers);
  napi_create_object(env, &ragged);
#define ENUM(obj, name, val)                                                   \
  napi_set_named_property(env, obj, name,                                      \
                          make_bigint(env, (uint64_t)(val)))
  ENUM(statuses, "TABLE_ABI_STATUS_OK", TABLE_ABI_STATUS_OK);
  ENUM(statuses, "TABLE_ABI_STATUS_INVALID_ARGUMENT", TABLE_ABI_STATUS_INVALID_ARGUMENT);
  ENUM(statuses, "TABLE_ABI_STATUS_ERROR", TABLE_ABI_STATUS_ERROR);
  ENUM(statuses, "TABLE_ABI_STATUS_NO_MEMORY", TABLE_ABI_STATUS_NO_MEMORY);
  ENUM(statuses, "TABLE_ABI_STATUS_IO_FAILURE", TABLE_ABI_STATUS_IO_FAILURE);
  ENUM(statuses, "TABLE_ABI_STATUS_EOF", TABLE_ABI_STATUS_EOF);
  const char *category_keys[] = {
      "TABLE_ABI_CATEGORY_NONE", "TABLE_ABI_CATEGORY_INVALID_UTF8",
      "TABLE_ABI_CATEGORY_INVALID_MODE", "TABLE_ABI_CATEGORY_UNEXPECTED_TOKEN",
      "TABLE_ABI_CATEGORY_INVALID_QUOTE",
      "TABLE_ABI_CATEGORY_UNTERMINATED_QUOTED_FIELD",
      "TABLE_ABI_CATEGORY_INVALID_CONTROL", "TABLE_ABI_CATEGORY_INVALID_RECORD",
      "TABLE_ABI_CATEGORY_INVALID_HEADER", "TABLE_ABI_CATEGORY_DUPLICATE_COLUMN",
      "TABLE_ABI_CATEGORY_INVALID_ROW_WIDTH", "TABLE_ABI_CATEGORY_RESOURCE_LIMIT",
      "TABLE_ABI_CATEGORY_UNSUPPORTED_REPRESENTATION",
      "TABLE_ABI_CATEGORY_IO_FAILURE", "TABLE_ABI_CATEGORY_OUTPUT_FAILURE"};
  for (int i = 0; i <= TABLE_ABI_CATEGORY_OUTPUT_FAILURE; ++i)
    ENUM(categories, category_keys[i], i);
  ENUM(modes, "csv", TABLE_ABI_MODE_CSV);
  ENUM(modes, "tsv", TABLE_ABI_MODE_TSV);
  ENUM(modes, "auto", TABLE_ABI_MODE_AUTO);
  ENUM(headers, "absent", TABLE_ABI_HEADER_ABSENT);
  ENUM(headers, "present", TABLE_ABI_HEADER_PRESENT);
  ENUM(ragged, "error", TABLE_ABI_RAGGED_ERROR);
  ENUM(ragged, "pad-empty", TABLE_ABI_RAGGED_PAD_EMPTY);
  ENUM(ragged, "truncate", TABLE_ABI_RAGGED_TRUNCATE);
#undef ENUM
  napi_set_named_property(env, result, "statuses", statuses);
  napi_set_named_property(env, result, "categories", categories);
  napi_set_named_property(env, result, "modes", modes);
  napi_set_named_property(env, result, "headers", headers);
  napi_set_named_property(env, result, "ragged", ragged);
  return result;
}

napi_value table_js_parse(napi_env env, napi_callback_info info) {
  size_t argc = 3;
  napi_value argv[3];
  if (!get_args(env, info, &argc, argv, NULL) || argc < 1)
    return throw_argument(env, "Expected bytes, optional options and lossless flag");
  napi_valuetype type;
  bool lossless = false;
  if (argc > 2 && napi_get_value_bool(env, argv[2], &lossless) != napi_ok)
    return throw_argument(env, "Lossless flag must be boolean");
  if (argc > 1 && napi_typeof(env, argv[1], &type) == napi_ok &&
      type == napi_boolean) {
    napi_get_value_bool(env, argv[1], &lossless);
    argv[1] = NULL;
  }
  return parse_common(env, argv[0], argc > 1 ? argv[1] : NULL, 0, lossless);
}

napi_value table_js_parse_file(napi_env env, napi_callback_info info) {
  size_t argc = 3;
  napi_value argv[3];
  if (!get_args(env, info, &argc, argv, NULL) || argc < 1)
    return throw_argument(env, "Expected path, optional options and lossless flag");
  bool lossless = false;
  if (argc > 2 && napi_get_value_bool(env, argv[2], &lossless) != napi_ok)
    return throw_argument(env, "Lossless flag must be boolean");
  return parse_common(env, argv[0], argc > 1 ? argv[1] : NULL, 1, lossless);
}

napi_value table_js_release(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1];
  if (!get_args(env, info, &argc, argv, NULL) || argc != 1)
    return throw_argument(env, "Expected native handle");
  js_handle *handle = NULL;
  if (napi_get_value_external(env, argv[0], (void **)&handle) != napi_ok ||
      handle == NULL)
    return undefined_value(env);
  if (!handle->released) {
    if (handle->tree != NULL)
      table_abi_source_tree_destroy(&handle->tree);
    else if (handle->kind == 1 && handle->table != NULL)
      table_abi_table_destroy(&handle->table);
    handle->released = 1;
  }
  return undefined_value(env);
}

static napi_value count_for(napi_env env, js_handle *handle, int column) {
  const table_abi_table *table =
      handle->tree != NULL ? table_abi_source_tree_table(handle->tree)
                           : handle->table;
  size_t count = column ? table_abi_column_count(table) : table_abi_row_count(table);
  return make_bigint(env, (uint64_t)count);
}

napi_value table_js_table_count(napi_env env, napi_callback_info info) {
  size_t argc = 2;
  napi_value argv[2];
  if (!get_args(env, info, &argc, argv, NULL) || argc != 2)
    return throw_argument(env, "Expected handle and count kind");
  js_handle *handle = get_table_handle(env, argv[0]);
  if (handle == NULL)
    return throw_closed(env);
  bool column = false;
  if (napi_get_value_bool(env, argv[1], &column) != napi_ok)
    return throw_argument(env, "Count kind must be boolean");
  return count_for(env, handle, column);
}

static int get_two_indices(napi_env env, size_t argc, napi_value *argv,
                           js_handle **handle, size_t *a, size_t *b) {
  if (argc != 3)
    return 0;
  *handle = get_table_handle(env, argv[0]);
  return *handle != NULL && get_index(env, argv[1], a) &&
         get_index(env, argv[2], b);
}

napi_value table_js_cell(napi_env env, napi_callback_info info) {
  size_t argc = 3, row, column;
  napi_value argv[3];
  js_handle *handle;
  if (!get_args(env, info, &argc, argv, NULL) ||
      !get_two_indices(env, argc, argv, &handle, &row, &column))
    return throw_argument(env, "Expected live table and nonnegative BigInt indexes");
  const table_abi_table *table =
      handle->tree != NULL ? table_abi_source_tree_table(handle->tree)
                           : handle->table;
  const unsigned char *data = NULL;
  size_t length = 0;
  if (!table_abi_cell(table, row, column, &data, &length))
    return undefined_value(env);
  return make_bytes(env, data, length);
}

napi_value table_js_column_name(napi_env env, napi_callback_info info) {
  size_t argc = 2, column;
  napi_value argv[2];
  if (!get_args(env, info, &argc, argv, NULL) || argc != 2)
    return throw_argument(env, "Expected table handle and column index");
  js_handle *handle = get_table_handle(env, argv[0]);
  if (handle == NULL || !get_index(env, argv[1], &column))
    return throw_argument(env, "Expected live table and nonnegative BigInt index");
  const table_abi_table *table =
      handle->tree != NULL ? table_abi_source_tree_table(handle->tree)
                           : handle->table;
  const unsigned char *data = NULL;
  size_t length = 0;
  if (!table_abi_column_name(table, column, &data, &length))
    return undefined_value(env);
  return make_bytes(env, data, length);
}

napi_value table_js_column_index(napi_env env, napi_callback_info info) {
  size_t argc = 2;
  napi_value argv[2];
  if (!get_args(env, info, &argc, argv, NULL) || argc != 2)
    return throw_argument(env, "Expected table handle and column name bytes");
  js_handle *handle = get_table_handle(env, argv[0]);
  const unsigned char *data;
  size_t length;
  if (handle == NULL || !get_bytes(env, argv[1], &data, &length))
    return throw_argument(env, "Expected live table and Uint8Array name");
  size_t column;
  const table_abi_table *table =
      handle->tree != NULL ? table_abi_source_tree_table(handle->tree)
                           : handle->table;
  if (!table_abi_column_index(table, data, length, &column))
    return undefined_value(env);
  return make_bigint(env, (uint64_t)column);
}

static napi_value bytes_call(napi_env env, js_handle *handle, int canonical,
                             napi_value opts_value) {
  table_abi_options options = {
      .struct_size = sizeof(options),
      .limits.struct_size = sizeof(options.limits),
  };
  table_abi_bytes result = {.struct_size = sizeof(result)};
  table_abi_error error = {.struct_size = sizeof(error)};
  table_abi_status status;
  table_abi_table *table = handle->tree != NULL
                               ? (table_abi_table *)table_abi_source_tree_table(
                                     handle->tree)
                               : handle->table;
  if (!options_from_js(env, opts_value, &options))
    return throw_argument(env, "Invalid options or 64-bit limit value");
  if (canonical)
    status = table_abi_canonical_bytes(table, &options.limits, &result, &error);
  else
    status = table_abi_marshal(table, &options, &result, &error);
  if (status != TABLE_ABI_STATUS_OK)
    return throw_status(env, status, &error);
  napi_value bytes = make_bytes(env, result.data, result.length);
  table_abi_bytes_destroy(&result);
  table_abi_error_clear(&error);
  return bytes;
}

static napi_value table_bytes_method(napi_env env, napi_callback_info info,
                                    int canonical) {
  size_t argc = 2;
  napi_value argv[2];
  if (!get_args(env, info, &argc, argv, NULL) || argc < 1)
    return throw_argument(env, "Expected live table handle");
  js_handle *handle = get_table_handle(env, argv[0]);
  if (handle == NULL)
    return throw_closed(env);
  return bytes_call(env, handle, canonical, argc > 1 ? argv[1] : NULL);
}

napi_value table_js_canonical(napi_env env, napi_callback_info info) {
  return table_bytes_method(env, info, 1);
}
napi_value table_js_marshal(napi_env env, napi_callback_info info) {
  return table_bytes_method(env, info, 0);
}

napi_value table_js_identity(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1];
  if (!get_args(env, info, &argc, argv, NULL) || argc != 1)
    return throw_argument(env, "Expected source tree handle");
  js_handle *handle = get_handle(env, argv[0], 2);
  if (handle == NULL)
    return throw_closed(env);
  table_abi_bytes result = {.struct_size = sizeof(result)};
  if (!table_abi_source_identity_copy(handle->tree, &result))
    return throw_argument(env, "Unable to copy source identity");
  napi_value bytes = make_bytes(env, result.data, result.length);
  table_abi_bytes_destroy(&result);
  return bytes;
}

napi_value table_js_span(napi_env env, napi_callback_info info) {
  size_t argc = 4, first, second;
  napi_value argv[4];
  if (!get_args(env, info, &argc, argv, NULL) || argc < 3 ||
      !get_index(env, argv[2], &first))
    return throw_argument(env, "Expected source tree and span indexes");
  js_handle *handle = get_handle(env, argv[0], 2);
  if (handle == NULL)
    return throw_closed(env);
  char *kind = NULL;
  if (!get_utf8(env, argv[1], &kind))
    return throw_argument(env, "Span kind must be a string");
  table_abi_source_span span = {.struct_size = sizeof(span)};
  bool found = false;
  if (strcmp(kind, "record") == 0 && argc == 3)
    found = table_abi_source_record_span(handle->tree, first, &span);
  else if (argc == 4 && get_index(env, argv[3], &second)) {
    if (strcmp(kind, "field") == 0)
      found = table_abi_source_field_span(handle->tree, first, second, &span);
    else if (strcmp(kind, "cell") == 0)
      found = table_abi_source_cell_span(handle->tree, first, second, &span);
  }
  free(kind);
  if (!found)
    return undefined_value(env);
  napi_value result;
  napi_create_object(env, &result);
  napi_set_named_property(env, result, "byteOffset",
                          make_bigint(env, span.byte_offset));
  napi_set_named_property(env, result, "byteLength",
                          make_bigint(env, span.byte_length));
  return result;
}

napi_value table_js_has_bom(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1], result;
  if (!get_args(env, info, &argc, argv, NULL) || argc != 1)
    return throw_argument(env, "Expected source tree handle");
  js_handle *handle = get_handle(env, argv[0], 2);
  if (handle == NULL)
    return throw_closed(env);
  napi_get_boolean(env, table_abi_source_tree_has_bom(handle->tree), &result);
  return result;
}

napi_value table_js_source_length(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1];
  if (!get_args(env, info, &argc, argv, NULL) || argc != 1)
    return throw_argument(env, "Expected source tree handle");
  js_handle *handle = get_handle(env, argv[0], 2);
  if (handle == NULL)
    return throw_closed(env);
  return make_bigint(env, (uint64_t)table_abi_source_tree_length(handle->tree));
}

napi_value table_js_source_table(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1];
  if (!get_args(env, info, &argc, argv, NULL) || argc != 1)
    return throw_argument(env, "Expected source tree handle");
  js_handle *tree = get_handle(env, argv[0], 2);
  if (tree == NULL)
    return throw_closed(env);
  js_handle *view = calloc(1, sizeof(*view));
  if (view == NULL)
    return throw_argument(env, "Unable to allocate table view");
  view->kind = 3;
  view->table = (table_abi_table *)table_abi_source_tree_table(tree->tree);
  view->released = 0;
  return wrap_handle(env, view);
}

napi_value table_js_default_options(napi_env env, napi_callback_info info) {
  (void)info;
  table_abi_options options = {
      .struct_size = sizeof(options),
      .limits.struct_size = sizeof(options.limits),
  };
  table_abi_error error = {.struct_size = sizeof(error)};
  if (table_abi_default_options(&options) != TABLE_ABI_STATUS_OK)
    return throw_status(env, TABLE_ABI_STATUS_ERROR, &error);
  napi_value result, limits;
  napi_create_object(env, &result);
  napi_create_object(env, &limits);
  set_string(env, result, "mode", "csv");
  set_string(env, result, "header", "absent");
  set_string(env, result, "ragged", "error");
  int64_t values[] = {
      options.limits.max_input_bytes, options.limits.max_records,
      options.limits.max_data_rows, options.limits.max_fields_per_record,
      options.limits.max_total_fields, options.limits.max_columns,
      options.limits.max_header_bytes, options.limits.max_cell_bytes,
      options.limits.max_total_cell_bytes,
      options.limits.max_retained_source_bytes,
      options.limits.max_syntax_metadata_units, options.limits.max_diagnostics,
      options.limits.max_diagnostic_bytes,
      options.limits.max_canonical_output_bytes};
  const char *names[] = {
      "maxInputBytes", "maxRecords", "maxDataRows", "maxFieldsPerRecord",
      "maxTotalFields", "maxColumns", "maxHeaderBytes", "maxCellBytes",
      "maxTotalCellBytes", "maxRetainedSourceBytes",
      "maxSyntaxMetadataUnits", "maxDiagnostics", "maxDiagnosticBytes",
      "maxCanonicalOutputBytes"};
  for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i)
    napi_set_named_property(env, limits, names[i],
                            make_bigint(env, (uint64_t)values[i]));
  napi_set_named_property(env, result, "limits", limits);
  return result;
}
