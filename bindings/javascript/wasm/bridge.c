#include "table_abi.h"

#include <stdlib.h>
#include <string.h>

/* The bridge keeps ABI structs in C so JS need not depend on their layout. */
typedef struct {
  table_abi_options options;
  table_abi_error error;
  table_abi_bytes output;
  table_abi_source_span span;
  const unsigned char *data;
  size_t length, index;
  void *handle;
} tbw_context;

tbw_context *tbw_new(void) {
  tbw_context *c = calloc(1, sizeof(*c));
  if (!c) return NULL;
  c->options.struct_size = sizeof(c->options);
  c->options.limits.struct_size = sizeof(c->options.limits);
  c->error.struct_size = sizeof(c->error);
  c->output.struct_size = sizeof(c->output);
  c->span.struct_size = sizeof(c->span);
  if (table_abi_default_options(&c->options) != TABLE_ABI_STATUS_OK) {
    free(c);
    return NULL;
  }
  return c;
}

void tbw_free(tbw_context *c) {
  if (!c) return;
  table_abi_bytes_destroy(&c->output);
  table_abi_error_clear(&c->error);
  free(c);
}

int tbw_enum(tbw_context *c, int field, int value) {
  if (field == 0) c->options.mode = value;
  else if (field == 1) c->options.header = value;
  else if (field == 2) c->options.ragged = value;
  else return 0;
  return 1;
}

static int64_t *limit_at(tbw_context *c, int i) {
  int64_t *limits[] = {
    &c->options.limits.max_input_bytes, &c->options.limits.max_records,
    &c->options.limits.max_data_rows, &c->options.limits.max_fields_per_record,
    &c->options.limits.max_total_fields, &c->options.limits.max_columns,
    &c->options.limits.max_header_bytes, &c->options.limits.max_cell_bytes,
    &c->options.limits.max_total_cell_bytes,
    &c->options.limits.max_retained_source_bytes,
    &c->options.limits.max_syntax_metadata_units, &c->options.limits.max_diagnostics,
    &c->options.limits.max_diagnostic_bytes,
    &c->options.limits.max_canonical_output_bytes
  };
  return i >= 0 && i < (int)(sizeof(limits) / sizeof(limits[0])) ? limits[i] : NULL;
}

int tbw_set_limit(tbw_context *c, int i, int64_t value) {
  int64_t *p = limit_at(c, i);
  if (!p) return 0;
  *p = value;
  return 1;
}
int64_t tbw_get_limit(tbw_context *c, int i) {
  int64_t *p = limit_at(c, i);
  return p ? *p : 0;
}
int tbw_get_enum(tbw_context *c, int i) {
  return i == 0 ? c->options.mode : i == 1 ? c->options.header : c->options.ragged;
}

int tbw_parse(tbw_context *c, const unsigned char *bytes, size_t length, int tree) {
  if (tree) {
    table_abi_source_tree *p = NULL;
    int status = table_abi_parse_lossless(bytes, length, &c->options, &p, &c->error);
    c->handle = p;
    return status;
  }
  table_abi_table *p = NULL;
  int status = table_abi_parse(bytes, length, &c->options, &p, &c->error);
  c->handle = p;
  return status;
}
void *tbw_handle(tbw_context *c) { return c->handle; }
void tbw_destroy(void *p, int tree) {
  if (tree) {
    table_abi_source_tree *t = p;
    table_abi_source_tree_destroy(&t);
  } else {
    table_abi_table *t = p;
    table_abi_table_destroy(&t);
  }
}
const table_abi_table *tbw_view(table_abi_source_tree *tree) {
  return table_abi_source_tree_table(tree);
}
size_t tbw_count(const table_abi_table *t, int column) {
  return column ? table_abi_column_count(t) : table_abi_row_count(t);
}
int tbw_cell(tbw_context *c, const table_abi_table *t, size_t r, size_t col) {
  return table_abi_cell(t, r, col, &c->data, &c->length);
}
int tbw_name(tbw_context *c, const table_abi_table *t, size_t col) {
  return table_abi_column_name(t, col, &c->data, &c->length);
}
int tbw_index(tbw_context *c, const table_abi_table *t,
              const unsigned char *name, size_t length) {
  return table_abi_column_index(t, name, length, &c->index);
}
size_t tbw_index_value(tbw_context *c) { return c->index; }
int tbw_encode(tbw_context *c, const table_abi_table *t, int canonical) {
  return canonical
      ? table_abi_canonical_bytes(t, &c->options.limits, &c->output, &c->error)
      : table_abi_marshal(t, &c->options, &c->output, &c->error);
}
int tbw_identity(tbw_context *c, const table_abi_source_tree *t) {
  return table_abi_source_identity_copy(t, &c->output);
}
const unsigned char *tbw_data(tbw_context *c, int owned) {
  return owned ? c->output.data : c->data;
}
size_t tbw_length(tbw_context *c, int owned) {
  return owned ? c->output.length : c->length;
}
int tbw_span(tbw_context *c, const table_abi_source_tree *t, int kind,
             size_t a, size_t b) {
  if (kind == 0) return table_abi_source_record_span(t, a, &c->span);
  if (kind == 1) return table_abi_source_field_span(t, a, b, &c->span);
  return table_abi_source_cell_span(t, a, b, &c->span);
}
uint64_t tbw_span_value(tbw_context *c, int i) {
  return i ? c->span.byte_length : c->span.byte_offset;
}
int tbw_bom(const table_abi_source_tree *t) { return table_abi_source_tree_has_bom(t); }
size_t tbw_source_length(const table_abi_source_tree *t) {
  return table_abi_source_tree_length(t);
}

/* Presence is returned separately so zero-valued diagnostics remain visible. */
int tbw_error_has(tbw_context *c, int i) {
  table_abi_error *e = &c->error;
  switch (i) {
  case 0: return e->has_position;
  case 1: return e->has_record;
  case 2: return e->has_field;
  case 3: return e->has_limit;
  case 4: return e->has_widths;
  case 5: return e->has_first_occurrence;
  case 6: return e->has_expected_actual;
  default: return 0;
  }
}
uint64_t tbw_error_value(tbw_context *c, int i) {
  table_abi_error *e = &c->error;
  switch (i) {
  case 0: return e->category;
  case 1: return e->position.byte_offset;
  case 2: return e->position.byte_length;
  case 3: return e->position.line;
  case 4: return e->position.column;
  case 5: return e->record;
  case 6: return e->field;
  case 7: return e->expected_width;
  case 8: return e->actual_width;
  case 9: return e->first_occurrence.byte_offset;
  case 10: return e->first_occurrence.byte_length;
  case 11: return e->first_occurrence.line;
  case 12: return e->first_occurrence.column;
  default: return 0;
  }
}
const char *tbw_error_string(tbw_context *c, int i) {
  if (i == 0) return c->error.limit;
  if (i == 1) return c->error.expected;
  return c->error.actual;
}
const char *tbw_category(tbw_context *c) {
  return table_abi_category_name(c->error.category);
}
