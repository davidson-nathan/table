#define PY_SSIZE_T_CLEAN
#include "table_py.h"

#include <string.h>

static PyObject *TableError;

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
  switch (category) {
  case TABLE_ABI_CATEGORY_NONE: return "TABLE_ABI_CATEGORY_NONE";
  case TABLE_ABI_CATEGORY_INVALID_UTF8: return "TABLE_ABI_CATEGORY_INVALID_UTF8";
  case TABLE_ABI_CATEGORY_INVALID_MODE: return "TABLE_ABI_CATEGORY_INVALID_MODE";
  case TABLE_ABI_CATEGORY_UNEXPECTED_TOKEN: return "TABLE_ABI_CATEGORY_UNEXPECTED_TOKEN";
  case TABLE_ABI_CATEGORY_INVALID_QUOTE: return "TABLE_ABI_CATEGORY_INVALID_QUOTE";
  case TABLE_ABI_CATEGORY_UNTERMINATED_QUOTED_FIELD: return "TABLE_ABI_CATEGORY_UNTERMINATED_QUOTED_FIELD";
  case TABLE_ABI_CATEGORY_INVALID_CONTROL: return "TABLE_ABI_CATEGORY_INVALID_CONTROL";
  case TABLE_ABI_CATEGORY_INVALID_RECORD: return "TABLE_ABI_CATEGORY_INVALID_RECORD";
  case TABLE_ABI_CATEGORY_INVALID_HEADER: return "TABLE_ABI_CATEGORY_INVALID_HEADER";
  case TABLE_ABI_CATEGORY_DUPLICATE_COLUMN: return "TABLE_ABI_CATEGORY_DUPLICATE_COLUMN";
  case TABLE_ABI_CATEGORY_INVALID_ROW_WIDTH: return "TABLE_ABI_CATEGORY_INVALID_ROW_WIDTH";
  case TABLE_ABI_CATEGORY_RESOURCE_LIMIT: return "TABLE_ABI_CATEGORY_RESOURCE_LIMIT";
  case TABLE_ABI_CATEGORY_UNSUPPORTED_REPRESENTATION: return "TABLE_ABI_CATEGORY_UNSUPPORTED_REPRESENTATION";
  case TABLE_ABI_CATEGORY_IO_FAILURE: return "TABLE_ABI_CATEGORY_IO_FAILURE";
  case TABLE_ABI_CATEGORY_OUTPUT_FAILURE: return "TABLE_ABI_CATEGORY_OUTPUT_FAILURE";
  default: return "TABLE_ABI_CATEGORY_UNKNOWN";
  }
}

static PyObject *position_dict(const table_abi_position *position) {
  PyObject *d = PyDict_New();
  if (d == NULL) return NULL;
#define SET_U64(key, value) do { PyObject *v = PyLong_FromUnsignedLongLong((unsigned long long)(value)); \
  if (v == NULL || PyDict_SetItemString(d, key, v) < 0) { Py_XDECREF(v); Py_DECREF(d); return NULL; } Py_DECREF(v); } while (0)
  SET_U64("byte_offset", position->byte_offset);
  SET_U64("byte_length", position->byte_length);
  SET_U64("line", position->line);
  SET_U64("column", position->column);
#undef SET_U64
  return d;
}

PyObject *table_py_error(table_abi_status status, table_abi_error *error) {
  const char *category = category_name(error == NULL ? TABLE_ABI_CATEGORY_NONE : error->category);
  const char *message = "table ABI operation failed";
  if (error != NULL) {
    switch (error->category) {
    case TABLE_ABI_CATEGORY_INVALID_UTF8: message = "source is not valid UTF-8"; break;
    case TABLE_ABI_CATEGORY_INVALID_MODE: message = "invalid table mode"; break;
    case TABLE_ABI_CATEGORY_INVALID_ROW_WIDTH: message = "row width does not match the table width"; break;
    case TABLE_ABI_CATEGORY_RESOURCE_LIMIT: message = "table resource limit exceeded"; break;
    case TABLE_ABI_CATEGORY_IO_FAILURE: message = "table input/output failed"; break;
    case TABLE_ABI_CATEGORY_DUPLICATE_COLUMN: message = "duplicate column name"; break;
    case TABLE_ABI_CATEGORY_INVALID_HEADER: message = "invalid header"; break;
    case TABLE_ABI_CATEGORY_INVALID_QUOTE: message = "invalid quote"; break;
    case TABLE_ABI_CATEGORY_UNTERMINATED_QUOTED_FIELD: message = "unterminated quoted field"; break;
    case TABLE_ABI_CATEGORY_INVALID_CONTROL: message = "invalid control character"; break;
    case TABLE_ABI_CATEGORY_INVALID_RECORD: message = "invalid record"; break;
    case TABLE_ABI_CATEGORY_UNEXPECTED_TOKEN: message = "unexpected token"; break;
    case TABLE_ABI_CATEGORY_UNSUPPORTED_REPRESENTATION: message = "unsupported representation"; break;
    case TABLE_ABI_CATEGORY_OUTPUT_FAILURE: message = "table output failed"; break;
    default: break;
    }
  }
  PyObject *exc = PyObject_CallFunction(TableError, "ssOs", status_name(status),
                                         category, Py_None, message);
  if (exc == NULL) return NULL;
  PyObject *value = PyUnicode_FromString(status_name(status));
  if (value == NULL || PyObject_SetAttrString(exc, "status", value) < 0) {
    Py_XDECREF(value); Py_DECREF(exc); return NULL;
  }
  Py_DECREF(value);
  value = PyUnicode_FromString(category);
  if (value == NULL || PyObject_SetAttrString(exc, "category", value) < 0) {
    Py_XDECREF(value); Py_DECREF(exc); return NULL;
  }
  Py_DECREF(value);
  value = PyUnicode_FromString(message);
  if (value == NULL || PyObject_SetAttrString(exc, "message", value) < 0) {
    Py_XDECREF(value); Py_DECREF(exc); return NULL;
  }
  Py_DECREF(value);
  PyObject *details = PyDict_New();
  if (details == NULL) { Py_DECREF(exc); return NULL; }
  if (error != NULL) {
#define DETAIL_BOOL(flag) (error->flag)
#define PUT_VALUE(key, value) do { if (PyDict_SetItemString(details, key, value) < 0) goto fail; } while (0)
#define PUT_U64(key, value) do { PyObject *v = PyLong_FromUnsignedLongLong((unsigned long long)(value)); \
  if (v == NULL) goto fail; int rc = PyDict_SetItemString(details, key, v); Py_DECREF(v); if (rc < 0) goto fail; } while (0)
    if (error->has_position) {
      PyObject *p = position_dict(&error->position);
      if (p == NULL) goto fail;
      PUT_VALUE("position", p);
      Py_DECREF(p);
    }
    if (error->has_record) PUT_U64("record", error->record);
    if (error->has_field) PUT_U64("field", error->field);
    if (error->has_limit && error->limit != NULL) {
      PyObject *v = PyUnicode_FromString(error->limit);
      if (v == NULL) goto fail;
      PUT_VALUE("limit", v);
      Py_DECREF(v);
    }
    if (error->has_widths) {
      PUT_U64("expected_width", error->expected_width);
      PUT_U64("actual_width", error->actual_width);
    }
    if (error->has_first_occurrence) {
      PyObject *v = position_dict(&error->first_occurrence);
      if (v == NULL) goto fail;
      PUT_VALUE("first_occurrence", v);
      Py_DECREF(v);
    }
    if (error->has_expected_actual) {
      if (error->expected != NULL) {
        PyObject *v = PyUnicode_FromString(error->expected);
        if (v == NULL) goto fail;
        PUT_VALUE("expected", v); Py_DECREF(v);
      }
      if (error->actual != NULL) {
        PyObject *v = PyUnicode_FromString(error->actual);
        if (v == NULL) goto fail;
        PUT_VALUE("actual", v); Py_DECREF(v);
      }
    }
#undef PUT_U64
#undef PUT_VALUE
  }
  if (PyObject_SetAttrString(exc, "details", details) < 0) goto fail;
  Py_DECREF(details);
  return exc;
fail:
  Py_DECREF(details);
  Py_DECREF(exc);
  return NULL;
}

static PyObject *raise_table_error(table_abi_status status,
                                  table_abi_error *error) {
  if (status == TABLE_ABI_STATUS_EOF) {
    table_abi_error_clear(error);
    PyErr_SetNone(PyExc_StopIteration);
    return NULL;
  }
  PyObject *exception = table_py_error(status, error);
  table_abi_error_clear(error);
  if (exception == NULL) return NULL;
  PyErr_SetObject(TableError, exception);
  Py_DECREF(exception);
  return NULL;
}

static int dict_long(PyObject *d, const char *key, int64_t *dst) {
  PyObject *v = PyDict_GetItemString(d, key);
  if (v == NULL) return 0;
  long long n = PyLong_AsLongLong(v);
  if (n == -1 && PyErr_Occurred()) return -1;
  *dst = (int64_t)n;
  return 0;
}

int table_py_options(PyObject *mapping, table_abi_options *o) {
  memset(o, 0, sizeof(*o));
  o->struct_size = sizeof(*o);
  o->limits.struct_size = sizeof(o->limits);
  table_abi_error error = {0};
  error.struct_size = sizeof(error);
  table_abi_status status = table_abi_default_options(o);
  if (status != TABLE_ABI_STATUS_OK) {
    raise_table_error(status, &error);
    return -1;
  }
  o->struct_size = sizeof(*o);
  o->limits.struct_size = sizeof(o->limits);
  if (mapping == NULL || mapping == Py_None) return 0;
  if (!PyDict_Check(mapping)) {
    PyErr_SetString(PyExc_TypeError, "options must be a dict");
    return -1;
  }
  PyObject *v;
  if ((v = PyDict_GetItemString(mapping, "mode")) != NULL) {
    const char *s = PyUnicode_AsUTF8(v);
    if (s == NULL) return -1;
    if (strcmp(s, "csv") == 0) o->mode = TABLE_ABI_MODE_CSV;
    else if (strcmp(s, "tsv") == 0) o->mode = TABLE_ABI_MODE_TSV;
    else if (strcmp(s, "auto") == 0) o->mode = TABLE_ABI_MODE_AUTO;
    else { PyErr_SetString(PyExc_ValueError, "mode must be csv, tsv, or auto"); return -1; }
  }
  if ((v = PyDict_GetItemString(mapping, "header")) != NULL) {
    int b = PyObject_IsTrue(v);
    if (b < 0) return -1;
    o->header = b ? TABLE_ABI_HEADER_PRESENT : TABLE_ABI_HEADER_ABSENT;
  }
  if ((v = PyDict_GetItemString(mapping, "ragged")) != NULL) {
    const char *s = PyUnicode_AsUTF8(v);
    if (s == NULL) return -1;
    if (strcmp(s, "error") == 0) o->ragged = TABLE_ABI_RAGGED_ERROR;
    else if (strcmp(s, "pad-empty") == 0) o->ragged = TABLE_ABI_RAGGED_PAD_EMPTY;
    else if (strcmp(s, "truncate") == 0) o->ragged = TABLE_ABI_RAGGED_TRUNCATE;
    else { PyErr_SetString(PyExc_ValueError, "invalid ragged policy"); return -1; }
  }
  PyObject *limits = PyDict_GetItemString(mapping, "limits");
  if (limits != NULL && limits != Py_None) {
    if (!PyDict_Check(limits)) { PyErr_SetString(PyExc_TypeError, "limits must be a dict"); return -1; }
#define LIMIT(key, member) do { if (dict_long(limits, key, &o->limits.member) < 0) return -1; } while (0)
    LIMIT("max_input_bytes", max_input_bytes);
    LIMIT("max_records", max_records);
    LIMIT("max_data_rows", max_data_rows);
    LIMIT("max_fields_per_record", max_fields_per_record);
    LIMIT("max_total_fields", max_total_fields);
    LIMIT("max_columns", max_columns);
    LIMIT("max_header_bytes", max_header_bytes);
    LIMIT("max_cell_bytes", max_cell_bytes);
    LIMIT("max_total_cell_bytes", max_total_cell_bytes);
    LIMIT("max_retained_source_bytes", max_retained_source_bytes);
    LIMIT("max_syntax_metadata_units", max_syntax_metadata_units);
    LIMIT("max_diagnostics", max_diagnostics);
    LIMIT("max_diagnostic_bytes", max_diagnostic_bytes);
    LIMIT("max_canonical_output_bytes", max_canonical_output_bytes);
#undef LIMIT
  }
  return 0;
}

static int table_check(TableObject *self) {
  if (self->handle == NULL ||
      (self->owner != NULL && ((SourceTreeObject *)self->owner)->handle == NULL)) {
    PyErr_SetString(PyExc_RuntimeError, "Table is closed");
    return -1;
  }
  return 0;
}
static int source_check(SourceTreeObject *self) {
  if (self->handle == NULL) { PyErr_SetString(PyExc_RuntimeError, "SourceTree is closed"); return -1; }
  return 0;
}
static PyObject *table_new(PyTypeObject *type, PyObject *args, PyObject *kw) {
  (void)args; (void)kw;
  TableObject *self = (TableObject *)type->tp_alloc(type, 0);
  if (self != NULL) { self->handle = NULL; self->owner = NULL; }
  return (PyObject *)self;
}
static void table_dealloc(TableObject *self) {
  if (self->handle != NULL && self->owner == NULL) table_abi_table_destroy(&self->handle);
  Py_XDECREF(self->owner);
  Py_TYPE(self)->tp_free((PyObject *)self);
}
static PyObject *table_close(TableObject *self, PyObject *unused) {
  (void)unused;
  if (self->handle != NULL && self->owner == NULL) table_abi_table_destroy(&self->handle);
  self->handle = NULL;
  Py_CLEAR(self->owner);
  Py_RETURN_NONE;
}
static PyObject *table_enter(TableObject *self, PyObject *unused) {
  (void)unused;
  if (table_check(self) < 0) return NULL;
  return Py_NewRef((PyObject *)self);
}
static PyObject *table_exit(TableObject *self, PyObject *args) {
  (void)args;
  return table_close(self, NULL);
}

static PyObject *parse_common(PyObject *cls, PyObject *source, PyObject *opts_obj,
                              int lossless, int is_file) {
  PyTypeObject *result_type = PyType_Check(cls) ? (PyTypeObject *)cls : NULL;
  table_abi_options opts;
  if (table_py_options(opts_obj, &opts) < 0) return NULL;
  table_abi_error error = {0}; error.struct_size = sizeof(error);
  if (is_file) {
    PyObject *path_bytes = PyUnicode_EncodeFSDefault(source);
    if (path_bytes == NULL) return NULL;
    char *path; Py_ssize_t path_len;
    if (PyBytes_AsStringAndSize(path_bytes, &path, &path_len) < 0) { Py_DECREF(path_bytes); return NULL; }
    (void)path_len;
    if (lossless) {
      table_abi_source_tree *tree = NULL;
      table_abi_status status;
      Py_BEGIN_ALLOW_THREADS
      status = table_abi_parse_file_lossless(path, &opts, &tree, &error);
      Py_END_ALLOW_THREADS
      Py_DECREF(path_bytes);
      if (status != TABLE_ABI_STATUS_OK) return raise_table_error(status, &error);
      SourceTreeObject *obj = (SourceTreeObject *)(result_type == NULL ? SourceTreeType.tp_alloc(&SourceTreeType, 0) : result_type->tp_alloc(result_type, 0));
      if (obj == NULL) { table_abi_source_tree_destroy(&tree); return NULL; }
      obj->handle = tree; obj->table_view = NULL; return (PyObject *)obj;
    }
    table_abi_table *table = NULL;
    table_abi_status status;
    Py_BEGIN_ALLOW_THREADS
    status = table_abi_parse_file(path, &opts, &table, &error);
    Py_END_ALLOW_THREADS
    Py_DECREF(path_bytes);
    if (status != TABLE_ABI_STATUS_OK) return raise_table_error(status, &error);
    TableObject *obj = (TableObject *)(result_type == NULL ? TableType.tp_alloc(&TableType, 0) : result_type->tp_alloc(result_type, 0));
    if (obj == NULL) { table_abi_table_destroy(&table); return NULL; }
    obj->handle = table; obj->owner = NULL; return (PyObject *)obj;
  }
  if (!PyBytes_Check(source)) { PyErr_SetString(PyExc_TypeError, "source must be bytes"); return NULL; }
  char *data; Py_ssize_t length;
  if (PyBytes_AsStringAndSize(source, &data, &length) < 0) return NULL;
  if (lossless) {
    table_abi_source_tree *tree = NULL; table_abi_status status;
    Py_BEGIN_ALLOW_THREADS
    status = table_abi_parse_lossless((const unsigned char *)data, (size_t)length, &opts, &tree, &error);
    Py_END_ALLOW_THREADS
    if (status != TABLE_ABI_STATUS_OK) return raise_table_error(status, &error);
    SourceTreeObject *obj = (SourceTreeObject *)(result_type == NULL ? SourceTreeType.tp_alloc(&SourceTreeType, 0) : result_type->tp_alloc(result_type, 0));
    if (obj == NULL) { table_abi_source_tree_destroy(&tree); return NULL; }
    obj->handle = tree; obj->table_view = NULL; return (PyObject *)obj;
  }
  table_abi_table *table = NULL; table_abi_status status;
  Py_BEGIN_ALLOW_THREADS
  status = table_abi_parse((const unsigned char *)data, (size_t)length, &opts, &table, &error);
  Py_END_ALLOW_THREADS
  if (status != TABLE_ABI_STATUS_OK) return raise_table_error(status, &error);
  TableObject *obj = (TableObject *)(result_type == NULL ? TableType.tp_alloc(&TableType, 0) : result_type->tp_alloc(result_type, 0));
  if (obj == NULL) { table_abi_table_destroy(&table); return NULL; }
  obj->handle = table; obj->owner = NULL; (void)cls; return (PyObject *)obj;
}

static PyObject *table_parse(PyObject *cls, PyObject *args, PyObject *kw) {
  static char *names[] = {"data", "options", NULL};
  PyObject *data, *options = Py_None;
  if (!PyArg_ParseTupleAndKeywords(args, kw, "O|O:parse", names, &data, &options)) return NULL;
  return parse_common(cls, data, options, 0, 0);
}
static PyObject *table_parse_file(PyObject *cls, PyObject *args, PyObject *kw) {
  static char *names[] = {"path", "options", NULL};
  PyObject *path, *options = Py_None;
  if (!PyArg_ParseTupleAndKeywords(args, kw, "U|O:parse_file", names, &path, &options)) return NULL;
  return parse_common(cls, path, options, 0, 1);
}
static PyObject *source_parse(PyObject *cls, PyObject *args, PyObject *kw) {
  static char *names[] = {"data", "options", NULL};
  PyObject *data, *options = Py_None;
  if (!PyArg_ParseTupleAndKeywords(args, kw, "O|O:parse", names, &data, &options)) return NULL;
  return parse_common(cls, data, options, 1, 0);
}
static PyObject *source_parse_file(PyObject *cls, PyObject *args, PyObject *kw) {
  static char *names[] = {"path", "options", NULL};
  PyObject *path, *options = Py_None;
  if (!PyArg_ParseTupleAndKeywords(args, kw, "U|O:parse_file", names, &path, &options)) return NULL;
  return parse_common(cls, path, options, 1, 1);
}

static PyObject *table_counts(TableObject *s, void *closure) {
  if (table_check(s) < 0) return NULL;
  return PyLong_FromSize_t(closure == NULL ? table_abi_row_count(s->handle) : table_abi_column_count(s->handle));
}
static PyObject *table_cell(TableObject *s, PyObject *args) {
  Py_ssize_t row, col;
  if (!PyArg_ParseTuple(args, "nn:cell", &row, &col)) return NULL;
  if (table_check(s) < 0) return NULL;
  if (row < 0 || col < 0) Py_RETURN_NONE;
  const unsigned char *data = NULL; size_t len = 0;
  if (!table_abi_cell(s->handle, (size_t)row, (size_t)col, &data, &len)) Py_RETURN_NONE;
  return PyBytes_FromStringAndSize((const char *)data, (Py_ssize_t)len);
}
static PyObject *table_column(TableObject *s, PyObject *arg) {
  Py_ssize_t col = PyLong_AsSsize_t(arg);
  if (col == -1 && PyErr_Occurred()) return NULL;
  if (table_check(s) < 0) return NULL;
  if (col < 0) Py_RETURN_NONE;
  const unsigned char *data = NULL; size_t len = 0;
  if (!table_abi_column_name(s->handle, (size_t)col, &data, &len)) Py_RETURN_NONE;
  return PyBytes_FromStringAndSize((const char *)data, (Py_ssize_t)len);
}
static PyObject *table_column_index(TableObject *s, PyObject *arg) {
  if (!PyBytes_Check(arg)) { PyErr_SetString(PyExc_TypeError, "column name must be bytes"); return NULL; }
  if (table_check(s) < 0) return NULL;
  char *name; Py_ssize_t len;
  if (PyBytes_AsStringAndSize(arg, &name, &len) < 0) return NULL;
  size_t col;
  if (!table_abi_column_index(s->handle, (const unsigned char *)name, (size_t)len, &col)) Py_RETURN_NONE;
  return PyLong_FromSize_t(col);
}
static PyObject *decode_bytes(PyObject *self, PyObject *args) {
  PyObject *value;
  if (!PyArg_ParseTuple(args, "O", &value)) return NULL;
  if (!PyBytes_Check(value)) { PyErr_SetString(PyExc_TypeError, "value must be bytes"); return NULL; }
  char *data; Py_ssize_t len;
  if (PyBytes_AsStringAndSize(value, &data, &len) < 0) return NULL;
  return PyUnicode_DecodeUTF8(data, len, "strict");
}
static PyObject *table_cell_text(TableObject *s, PyObject *args) {
  PyObject *value = table_cell(s, args);
  if (value == NULL || value == Py_None) return value;
  PyObject *decoded = PyUnicode_DecodeUTF8(PyBytes_AS_STRING(value),
                                            PyBytes_GET_SIZE(value), "strict");
  Py_DECREF(value);
  return decoded;
}
static PyObject *table_column_text(TableObject *s, PyObject *arg) {
  PyObject *value = table_column(s, arg);
  if (value == NULL || value == Py_None) return value;
  PyObject *decoded = PyUnicode_DecodeUTF8(PyBytes_AS_STRING(value),
                                            PyBytes_GET_SIZE(value), "strict");
  Py_DECREF(value);
  return decoded;
}
static PyObject *table_canonical(TableObject *s, PyObject *args, PyObject *kw) {
  static char *names[] = {"limits", NULL}; PyObject *lim = Py_None;
  if (!PyArg_ParseTupleAndKeywords(args, kw, "|O:canonical_bytes", names, &lim)) return NULL;
  if (table_check(s) < 0) return NULL;
  table_abi_limits limits = {0};
  limits.struct_size = sizeof(limits);
  table_abi_status default_status = table_abi_default_limits(&limits);
  if (default_status != TABLE_ABI_STATUS_OK) {
    table_abi_error default_error = {0};
    default_error.struct_size = sizeof(default_error);
    return raise_table_error(default_status, &default_error);
  }
  limits.struct_size = sizeof(limits);
  if (lim != Py_None) {
    if (!PyDict_Check(lim)) { PyErr_SetString(PyExc_TypeError, "limits must be a dict"); return NULL; }
    PyObject *mapping = Py_BuildValue("{s:O}", "limits", lim);
    if (mapping == NULL) return NULL;
    table_abi_options opts;
    int rc = table_py_options(mapping, &opts);
    Py_DECREF(mapping);
    if (rc < 0) return NULL;
    limits = opts.limits;
  }
  table_abi_bytes bytes = {0}; bytes.struct_size = sizeof(bytes);
  table_abi_error error = {0}; error.struct_size = sizeof(error); table_abi_status status;
  Py_BEGIN_ALLOW_THREADS
  status = table_abi_canonical_bytes(s->handle, &limits, &bytes, &error);
  Py_END_ALLOW_THREADS
  if (status != TABLE_ABI_STATUS_OK) return raise_table_error(status, &error);
  PyObject *out = PyBytes_FromStringAndSize((const char *)bytes.data, (Py_ssize_t)bytes.length);
  table_abi_bytes_destroy(&bytes); return out;
}
static PyObject *table_marshal(TableObject *s, PyObject *args, PyObject *kw) {
  static char *names[] = {"options", NULL}; PyObject *obj = Py_None;
  if (!PyArg_ParseTupleAndKeywords(args, kw, "|O:marshal", names, &obj)) return NULL;
  if (table_check(s) < 0) return NULL;
  table_abi_options options; if (table_py_options(obj, &options) < 0) return NULL;
  table_abi_bytes bytes = {0}; bytes.struct_size = sizeof(bytes);
  table_abi_error error = {0}; error.struct_size = sizeof(error); table_abi_status status;
  Py_BEGIN_ALLOW_THREADS
  status = table_abi_marshal(s->handle, &options, &bytes, &error);
  Py_END_ALLOW_THREADS
  if (status != TABLE_ABI_STATUS_OK) return raise_table_error(status, &error);
  PyObject *out = PyBytes_FromStringAndSize((const char *)bytes.data, (Py_ssize_t)bytes.length);
  table_abi_bytes_destroy(&bytes); return out;
}
static PyObject *source_close(SourceTreeObject *s, PyObject *unused) {
  (void)unused;
  if (s->handle != NULL) table_abi_source_tree_destroy(&s->handle);
  Py_RETURN_NONE;
}
static PyObject *source_enter(SourceTreeObject *s, PyObject *unused) {
  (void)unused;
  if (source_check(s) < 0) return NULL;
  return Py_NewRef((PyObject *)s);
}
static PyObject *source_exit(SourceTreeObject *s, PyObject *args) {
  (void)args;
  return source_close(s, NULL);
}
static void source_dealloc(SourceTreeObject *s) {
  if (s->handle != NULL) table_abi_source_tree_destroy(&s->handle);
  Py_TYPE(s)->tp_free((PyObject *)s);
}
static PyObject *source_identity(SourceTreeObject *s, PyObject *unused) {
  (void)unused; if (source_check(s) < 0) return NULL;
  table_abi_bytes b = {0}; b.struct_size = sizeof(b);
  if (!table_abi_source_identity_copy(s->handle, &b)) { PyErr_SetString(PyExc_RuntimeError, "source identity unavailable"); return NULL; }
  PyObject *out = PyBytes_FromStringAndSize((const char *)b.data, (Py_ssize_t)b.length);
  table_abi_bytes_destroy(&b); return out;
}
static PyObject *source_length(SourceTreeObject *s, void *unused) { (void)unused; if (source_check(s)<0)return NULL; return PyLong_FromSize_t(table_abi_source_tree_length(s->handle)); }
static PyObject *source_bom(SourceTreeObject *s, void *unused) { (void)unused; if (source_check(s)<0)return NULL; return PyBool_FromLong(table_abi_source_tree_has_bom(s->handle)); }
static PyObject *source_table(SourceTreeObject *s, void *unused) {
  (void)unused; if (source_check(s)<0)return NULL;
  TableObject *view = (TableObject *)TableType.tp_alloc(&TableType, 0);
  if (view == NULL) return NULL;
  view->handle = (table_abi_table *)table_abi_source_tree_table(s->handle);
  view->owner = Py_NewRef((PyObject *)s);
  return (PyObject *)view;
}
static PyObject *span_result(table_abi_source_span *span, int ok) {
  if (!ok) Py_RETURN_NONE;
  return Py_BuildValue("(KK)", (unsigned long long)span->byte_offset,
                       (unsigned long long)span->byte_length);
}
static PyObject *source_record_span(SourceTreeObject *s, PyObject *arg) {
  Py_ssize_t record = PyLong_AsSsize_t(arg); if (record == -1 && PyErr_Occurred())return NULL;
  if (source_check(s)<0)return NULL;
  table_abi_source_span span = {0}; span.struct_size = sizeof(span);
  return span_result(&span, record >= 0 && table_abi_source_record_span(s->handle, (size_t)record, &span));
}
static PyObject *source_field_span(SourceTreeObject *s, PyObject *args) {
  Py_ssize_t record, field; if(!PyArg_ParseTuple(args,"nn:field_span",&record,&field))return NULL;
  if(source_check(s)<0)return NULL;
  table_abi_source_span span={0}; span.struct_size=sizeof(span);
  return span_result(&span,record>=0&&field>=0&&table_abi_source_field_span(s->handle,(size_t)record,(size_t)field,&span));
}
static PyObject *source_cell_span(SourceTreeObject *s, PyObject *args) {
  Py_ssize_t row,col; if(!PyArg_ParseTuple(args,"nn:cell_span",&row,&col))return NULL;
  if(source_check(s)<0)return NULL;
  table_abi_source_span span={0}; span.struct_size=sizeof(span);
  return span_result(&span,row>=0&&col>=0&&table_abi_source_cell_span(s->handle,(size_t)row,(size_t)col,&span));
}

static PyMethodDef table_methods[] = {
    {"parse", (PyCFunction)(void(*)(void))table_parse, METH_VARARGS|METH_KEYWORDS|METH_CLASS, NULL},
    {"parse_file", (PyCFunction)(void(*)(void))table_parse_file, METH_VARARGS|METH_KEYWORDS|METH_CLASS, NULL},
    {"close", (PyCFunction)table_close, METH_NOARGS, NULL},
    {"__enter__", (PyCFunction)table_enter, METH_NOARGS, NULL},
    {"__exit__", (PyCFunction)table_exit, METH_VARARGS, NULL},
    {"cell", (PyCFunction)table_cell, METH_VARARGS, NULL},
    {"cell_text", (PyCFunction)table_cell_text, METH_VARARGS, NULL},
    {"column", (PyCFunction)table_column, METH_O, NULL},
    {"column_text", (PyCFunction)table_column_text, METH_O, NULL},
    {"column_index", (PyCFunction)table_column_index, METH_O, NULL},
    {"decode_text", (PyCFunction)decode_bytes, METH_VARARGS|METH_STATIC, NULL},
    {"canonical_bytes", (PyCFunction)(void(*)(void))table_canonical, METH_VARARGS|METH_KEYWORDS, NULL},
    {"marshal", (PyCFunction)(void(*)(void))table_marshal, METH_VARARGS|METH_KEYWORDS, NULL},
    {NULL,NULL,0,NULL}};
static PyGetSetDef table_getset[] = {
    {"row_count",(getter)table_counts,NULL,NULL,NULL},
    {"column_count",(getter)table_counts,NULL,NULL,(void *)1},
    {NULL,NULL,NULL,NULL,NULL}};
static PyMethodDef source_methods[] = {
    {"parse",(PyCFunction)(void(*)(void))source_parse,METH_VARARGS|METH_KEYWORDS|METH_CLASS,NULL},
    {"parse_file",(PyCFunction)(void(*)(void))source_parse_file,METH_VARARGS|METH_KEYWORDS|METH_CLASS,NULL},
    {"close",(PyCFunction)source_close,METH_NOARGS,NULL},
    {"__enter__",(PyCFunction)source_enter,METH_NOARGS,NULL},
    {"__exit__",(PyCFunction)source_exit,METH_VARARGS,NULL},
    {"identity_bytes",(PyCFunction)source_identity,METH_NOARGS,NULL},
    {"record_span",(PyCFunction)source_record_span,METH_O,NULL},
    {"field_span",(PyCFunction)source_field_span,METH_VARARGS,NULL},
    {"cell_span",(PyCFunction)source_cell_span,METH_VARARGS,NULL},
    {NULL,NULL,0,NULL}};
static PyGetSetDef source_getset[] = {
    {"source_length",(getter)source_length,NULL,NULL,NULL},
    {"has_bom",(getter)source_bom,NULL,NULL,NULL},
    {"table",(getter)source_table,NULL,NULL,NULL},
    {NULL,NULL,NULL,NULL,NULL}};
static PyObject *source_new(PyTypeObject *type, PyObject *args, PyObject *kw) {
  (void)args; (void)kw;
  SourceTreeObject *self = (SourceTreeObject *)type->tp_alloc(type, 0);
  if (self != NULL) { self->handle = NULL; self->table_view = NULL; }
  return (PyObject *)self;
}

PyTypeObject TableType = {
    PyVarObject_HEAD_INIT(NULL,0)
    .tp_name="table.Table", .tp_basicsize=sizeof(TableObject), .tp_dealloc=(destructor)table_dealloc,
    .tp_flags=Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE, .tp_methods=table_methods, .tp_getset=table_getset, .tp_new=table_new};
PyTypeObject SourceTreeType = {
    PyVarObject_HEAD_INIT(NULL,0)
    .tp_name="table.SourceTree", .tp_basicsize=sizeof(SourceTreeObject), .tp_dealloc=(destructor)source_dealloc,
    .tp_flags=Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE, .tp_methods=source_methods, .tp_getset=source_getset, .tp_new=source_new};

PyObject *table_py_abi_version(PyObject *self, PyObject *unused) {
  (void)self; (void)unused; return PyUnicode_FromString("1.0");
}
int table_py_add_types(PyObject *module) {
  TableError = PyErr_NewException("table.TableError", PyExc_Exception, NULL);
  if (TableError == NULL) return -1;
  if (PyModule_AddObjectRef(module,"TableError",TableError)<0)return -1;
  for (int i = TABLE_ABI_STATUS_OK; i <= TABLE_ABI_STATUS_EOF; ++i)
    if (PyModule_AddIntConstant(module, status_name(i), i) < 0) return -1;
  for (int i = TABLE_ABI_CATEGORY_NONE; i <= TABLE_ABI_CATEGORY_OUTPUT_FAILURE; ++i)
    if (PyModule_AddIntConstant(module, category_name(i), i) < 0) return -1;
  if (PyType_Ready(&TableType)<0||PyType_Ready(&SourceTreeType)<0)return -1;
  if (PyModule_AddObjectRef(module,"Table",(PyObject *)&TableType)<0||PyModule_AddObjectRef(module,"SourceTree",(PyObject *)&SourceTreeType)<0)return -1;
  return 0;
}
