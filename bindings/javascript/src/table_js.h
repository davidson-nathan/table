#ifndef TABLE_JS_H
#define TABLE_JS_H

#include <node_api.h>
#include "table_abi.h"

napi_value table_js_abi_version(napi_env env, napi_callback_info info);
napi_value table_js_roundtrip_bigint(napi_env env, napi_callback_info info);
napi_value table_js_constants(napi_env env, napi_callback_info info);
napi_value table_js_parse(napi_env env, napi_callback_info info);
napi_value table_js_parse_file(napi_env env, napi_callback_info info);
napi_value table_js_release(napi_env env, napi_callback_info info);
napi_value table_js_table_count(napi_env env, napi_callback_info info);
napi_value table_js_cell(napi_env env, napi_callback_info info);
napi_value table_js_column_name(napi_env env, napi_callback_info info);
napi_value table_js_column_index(napi_env env, napi_callback_info info);
napi_value table_js_canonical(napi_env env, napi_callback_info info);
napi_value table_js_marshal(napi_env env, napi_callback_info info);
napi_value table_js_identity(napi_env env, napi_callback_info info);
napi_value table_js_span(napi_env env, napi_callback_info info);
napi_value table_js_has_bom(napi_env env, napi_callback_info info);
napi_value table_js_source_length(napi_env env, napi_callback_info info);
napi_value table_js_source_table(napi_env env, napi_callback_info info);
napi_value table_js_default_options(napi_env env, napi_callback_info info);

#endif
