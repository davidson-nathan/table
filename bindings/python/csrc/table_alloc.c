#include "table_internal.h"

#include <stdlib.h>

#ifdef TABLE_ENABLE_TEST_HOOKS
static _Thread_local size_t allocation_count;
static _Thread_local size_t fail_index = SIZE_MAX;

void table_test_alloc_fail_after(size_t allocation_index) {
  allocation_count = 0U;
  fail_index = allocation_index;
}

void table_test_alloc_disable(void) {
  allocation_count = 0U;
  fail_index = SIZE_MAX;
}

size_t table_test_alloc_count(void) { return allocation_count; }

static bool should_fail(void) {
  size_t current = allocation_count;
  if (allocation_count < SIZE_MAX) {
    allocation_count++;
  }
  return current == fail_index;
}
#else
static bool should_fail(void) { return false; }
#endif

void *table_alloc(size_t size) {
  if (size == 0U) {
    size = 1U;
  }
  return should_fail() ? NULL : malloc(size);
}

void *table_calloc(size_t count, size_t size) {
  size_t total;
  if (!table_size_mul(count, size, &total)) {
    return NULL;
  }
  if (total == 0U) {
    total = 1U;
  }
  return should_fail() ? NULL : calloc(1U, total);
}

void *table_realloc(void *pointer, size_t size) {
  if (size == 0U) {
    size = 1U;
  }
  return should_fail() ? NULL : realloc(pointer, size);
}

void table_dealloc(void *pointer) { free(pointer); }

bool table_size_add(size_t left, size_t right, size_t *result) {
  if (result == NULL || right > SIZE_MAX - left) {
    return false;
  }
  *result = left + right;
  return true;
}

bool table_size_mul(size_t left, size_t right, size_t *result) {
  if (result == NULL || (left != 0U && right > SIZE_MAX / left)) {
    return false;
  }
  *result = left * right;
  return true;
}

bool table_normalize_limits(const TableLimits *source, TableLimits *normalized,
                            const char **invalid_limit) {
  static const int64_t defaults[] = {
      INT64_C(16777216), INT64_C(1000000),  INT64_C(1000000),  INT64_C(16384),
      INT64_C(16777216), INT64_C(16384),    INT64_C(1048576),  INT64_C(1048576),
      INT64_C(67108864), INT64_C(16777216), INT64_C(16777216), INT64_C(1),
      INT64_C(65536),    INT64_C(67108864)};
  static const char *const names[] = {"max_input_bytes",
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
  TableLimits input = source == NULL ? (TableLimits){0} : *source;
  int64_t values[14];
  TableLimits output;
  size_t index;
  if (normalized == NULL) {
    return false;
  }
  {
    const int64_t supplied[14] = {input.max_input_bytes,
                                  input.max_records,
                                  input.max_data_rows,
                                  input.max_fields_per_record,
                                  input.max_total_fields,
                                  input.max_columns,
                                  input.max_header_bytes,
                                  input.max_cell_bytes,
                                  input.max_total_cell_bytes,
                                  input.max_retained_source_bytes,
                                  input.max_syntax_metadata_units,
                                  input.max_diagnostics,
                                  input.max_diagnostic_bytes,
                                  input.max_canonical_output_bytes};
    for (index = 0U; index < sizeof(names) / sizeof(names[0]); index++) {
      int64_t value = supplied[index];
      if (value < 0) {
        if (invalid_limit != NULL) {
          *invalid_limit = names[index];
        }
        return false;
      }
      values[index] = value == 0 ? defaults[index] : value;
    }
  }
  output =
      (TableLimits){values[0],  values[1],  values[2],  values[3], values[4],
                    values[5],  values[6],  values[7],  values[8], values[9],
                    values[10], values[11], values[12], values[13]};
  *normalized = output;
  if (invalid_limit != NULL) {
    *invalid_limit = NULL;
  }
  return true;
}
