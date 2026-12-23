#include "table_py.h"

static PyMethodDef module_methods[] = {
    {"abi_version", table_py_abi_version, METH_NOARGS,
     "Return the required C ABI version token."},
    {NULL, NULL, 0, NULL}};

static struct PyModuleDef module_definition = {
    PyModuleDef_HEAD_INIT, "_table", NULL, -1, module_methods};

PyMODINIT_FUNC PyInit__table(void) {
  PyObject *module = PyModule_Create(&module_definition);
  if (module == NULL) {
    return NULL;
  }
  if (table_py_add_types(module) < 0) {
    Py_DECREF(module);
    return NULL;
  }
  return module;
}
