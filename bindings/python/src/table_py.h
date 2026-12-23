#ifndef TABLE_PY_H
#define TABLE_PY_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "table_abi.h"

typedef struct {
  PyObject_HEAD
  table_abi_table *handle;
  PyObject *owner;
} TableObject;

typedef struct {
  PyObject_HEAD
  table_abi_source_tree *handle;
  TableObject *table_view;
} SourceTreeObject;

extern PyTypeObject TableType;
extern PyTypeObject SourceTreeType;

PyObject *table_py_abi_version(PyObject *self, PyObject *unused);
int table_py_add_types(PyObject *module);
PyObject *table_py_error(table_abi_status status, table_abi_error *error);
int table_py_options(PyObject *mapping, table_abi_options *options);

#endif
