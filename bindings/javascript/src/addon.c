#include "table_js.h"

#define METHOD(name, fn)                                                       \
  { name, NULL, fn, NULL, NULL, NULL, napi_default, NULL }

static napi_value initialize(napi_env env, napi_value exports) {
  napi_property_descriptor methods[] = {
      METHOD("abiVersion", table_js_abi_version),
      METHOD("_roundTripBigInt", table_js_roundtrip_bigint),
      METHOD("constants", table_js_constants),
      METHOD("_parse", table_js_parse),
      METHOD("_parseFile", table_js_parse_file),
      METHOD("_release", table_js_release),
      METHOD("_tableCount", table_js_table_count),
      METHOD("_cell", table_js_cell),
      METHOD("_columnName", table_js_column_name),
      METHOD("_columnIndex", table_js_column_index),
      METHOD("_canonical", table_js_canonical),
      METHOD("_marshal", table_js_marshal),
      METHOD("_identity", table_js_identity),
      METHOD("_span", table_js_span),
      METHOD("_hasBom", table_js_has_bom),
      METHOD("_sourceLength", table_js_source_length),
      METHOD("_sourceTable", table_js_source_table),
      METHOD("_defaultOptions", table_js_default_options)};
  if (napi_define_properties(env, exports,
                            sizeof(methods) / sizeof(methods[0]),
                            methods) != napi_ok) {
    return NULL;
  }
  return exports;
}

NAPI_MODULE(NODE_GYP_MODULE_NAME, initialize)
