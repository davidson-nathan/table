export interface WasmModule {
  HEAPU8: Uint8Array;
  _malloc(size: number): number;
  _free(ptr: number): void;
  _tbw_new(): number;
  _tbw_free(c: number): void;
  _tbw_enum(c: number, field: number, value: number): number;
  _tbw_set_limit(c: number, field: number, value: bigint): number;
  _tbw_get_limit(c: number, field: number): bigint;
  _tbw_get_enum(c: number, field: number): number;
  _tbw_parse(c: number, p: number, length: number, tree: number): number;
  _tbw_handle(c: number): number;
  _tbw_destroy(p: number, tree: number): void;
  _tbw_view(p: number): number;
  _tbw_count(p: number, column: number): number;
  _tbw_cell(c: number, p: number, row: number, col: number): number;
  _tbw_name(c: number, p: number, col: number): number;
  _tbw_index(c: number, p: number, name: number, length: number): number;
  _tbw_index_value(c: number): number;
  _tbw_encode(c: number, p: number, canonical: number): number;
  _tbw_identity(c: number, p: number): number;
  _tbw_data(c: number, owned: number): number;
  _tbw_length(c: number, owned: number): number;
  _tbw_span(c: number, p: number, kind: number, a: number, b: number): number;
  _tbw_span_value(c: number, field: number): bigint;
  _tbw_bom(p: number): number;
  _tbw_source_length(p: number): number;
  _tbw_error_has(c: number, field: number): number;
  _tbw_error_value(c: number, field: number): bigint;
  _tbw_error_string(c: number, field: number): number;
  _tbw_category(c: number): number;
}
export interface WasmOptions {
  wasmBinary?: Uint8Array;
  locateFile?: (path: string, prefix: string) => string;
}
export default function createModule(options?: WasmOptions): Promise<WasmModule>;
