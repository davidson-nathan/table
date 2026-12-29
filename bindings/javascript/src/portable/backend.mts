import createModule from './table_wasm.mjs';
import type { WasmModule } from './table_wasm.mjs';
import type { Options, Limits, DefaultLimits, Position, SourceSpan } from '../native.js';
export type {
  Mode, HeaderMode, RaggedPolicy, Options, Limits, DefaultLimits, Position, SourceSpan,
} from '../native.js';
export interface WasmOptions {
  /** Supply the compiled bytes when the runtime cannot fetch file URLs. */
  wasmBinary?: Uint8Array;
  /** Override the URL used to load the WebAssembly binary. */
  locateFile?: (path: string, prefix: string) => string;
}

let moduleInstance: WasmModule | undefined;
let initialization: Promise<void> | undefined;

/** Initialize once before using the synchronous table API. Concurrent calls share initialization. */
export function initTableWasm(options?: WasmOptions): Promise<void> {
  if (!initialization) {
    initialization = createModule(options).then(m => { moduleInstance = m; }).catch(error => {
      initialization = undefined;
      throw error;
    });
  }
  return initialization;
}

function wasm(): WasmModule {
  if (!moduleInstance) throw new Error('Call and await initTableWasm() before using the WebAssembly binding');
  return moduleInstance;
}

const limitNames = [
  'maxInputBytes', 'maxRecords', 'maxDataRows', 'maxFieldsPerRecord',
  'maxTotalFields', 'maxColumns', 'maxHeaderBytes', 'maxCellBytes',
  'maxTotalCellBytes', 'maxRetainedSourceBytes', 'maxSyntaxMetadataUnits',
  'maxDiagnostics', 'maxDiagnosticBytes', 'maxCanonicalOutputBytes',
] as const;
const modes = ['csv', 'tsv', 'auto'] as const;
const headers = ['absent', 'present'] as const;
const ragged = ['error', 'pad-empty', 'truncate'] as const;
const statuses = [
  'TABLE_ABI_STATUS_OK', 'TABLE_ABI_STATUS_INVALID_ARGUMENT', 'TABLE_ABI_STATUS_ERROR',
  'TABLE_ABI_STATUS_NO_MEMORY', 'TABLE_ABI_STATUS_IO_FAILURE', 'TABLE_ABI_STATUS_EOF',
];
const categories = [
  'NONE', 'INVALID_UTF8', 'INVALID_MODE', 'UNEXPECTED_TOKEN', 'INVALID_QUOTE',
  'UNTERMINATED_QUOTED_FIELD', 'INVALID_CONTROL', 'INVALID_RECORD', 'INVALID_HEADER',
  'DUPLICATE_COLUMN', 'INVALID_ROW_WIDTH', 'RESOURCE_LIMIT', 'UNSUPPORTED_REPRESENTATION',
  'IO_FAILURE', 'OUTPUT_FAILURE',
];
const numbered = (names: readonly string[]): Record<string, bigint> =>
  Object.fromEntries(names.map((name, i) => [name, BigInt(i)]));
export const constants = {
  statuses: numbered(statuses),
  categories: numbered(categories.map(name => 'TABLE_ABI_CATEGORY_' + name)),
  modes: numbered(modes), headers: numbered(headers), ragged: numbered(ragged),
};
export function abiVersion(): '1.0' { return '1.0'; }

function context<T>(options: Options | undefined, fn: (m: WasmModule, c: number) => T): T {
  const m = wasm();
  const c = m._tbw_new();
  if (!c) throw new Error('Unable to allocate WebAssembly context');
  try {
    for (const [field, values, key] of [
      [0, modes, 'mode'], [1, headers, 'header'], [2, ragged, 'ragged'],
    ] as const) {
      const value = options?.[key];
      if (value !== undefined) {
        const index = (values as readonly string[]).indexOf(value);
        if (index < 0) throw new TypeError('Invalid ' + key);
        m._tbw_enum(c, field, index);
      }
    }
    limitNames.forEach((key, i) => {
      const value = options?.limits?.[key];
      if (value === undefined) return;
      const n = integer(value, key);
      if (n < -(1n << 63n) || n >= (1n << 63n)) throw new RangeError(key + ' is outside int64 range');
      m._tbw_set_limit(c, i, n);
    });
    return fn(m, c);
  } finally {
    m._tbw_free(c);
  }
}

function integer(value: number | bigint, name: string): bigint {
  if (typeof value === 'bigint') return value;
  if (!Number.isSafeInteger(value)) throw new RangeError(name + ' must be a safe integer or BigInt');
  return BigInt(value);
}
function index(value: number | bigint, name: string): number {
  const n = integer(value, name);
  if (n < 0n) throw new RangeError(name + ' must not be negative');
  // size_t is 32 bits in the WebAssembly build. Out-of-range lookups cannot match.
  return n > 0xffffffffn ? -1 : Number(n);
}
function safeNumber(n: bigint, name: string): number {
  if (n > BigInt(Number.MAX_SAFE_INTEGER)) throw new RangeError(name + ' cannot be represented safely as a number');
  return Number(n);
}
function withBytes<T>(m: WasmModule, bytes: Uint8Array, fn: (p: number) => T): T {
  if (!(bytes instanceof Uint8Array)) throw new TypeError('Source must be a Uint8Array');
  const p = m._malloc(Math.max(1, bytes.length));
  if (!p) throw new Error('Unable to allocate WebAssembly memory');
  try {
    m.HEAPU8.set(bytes, p);
    return fn(p);
  } finally {
    m._free(p);
  }
}
const decoder = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true });
const encoder = new TextEncoder();
function stringAt(m: WasmModule, p: number): string | undefined {
  if (!p) return undefined;
  let end = p;
  while (end < m.HEAPU8.length && m.HEAPU8[end] !== 0) end++;
  return decoder.decode(m.HEAPU8.subarray(p, end));
}
function readBytes(m: WasmModule, c: number, owned: number): Uint8Array {
  const p = m._tbw_data(c, owned);
  const length = m._tbw_length(c, owned);
  return length ? m.HEAPU8.slice(p, p + length) : new Uint8Array();
}
function check(m: WasmModule, c: number, status: number): void {
  if (status === 0) return;
  const category = stringAt(m, m._tbw_category(c)) ?? '';
  const name = statuses[status] ?? 'TABLE_ABI_STATUS_UNKNOWN';
  const error = Object.assign(new Error(name + ': ' + category), { status: name, category });
  const fields = error as typeof error & Record<string, unknown>;
  const v = (i: number) => m._tbw_error_value(c, i);
  const position = (i: number): Position => ({
    byteOffset: v(i), byteLength: v(i + 1), line: v(i + 2), column: v(i + 3),
  });
  if (m._tbw_error_has(c, 0)) fields.position = position(1);
  if (m._tbw_error_has(c, 1)) fields.record = v(5);
  if (m._tbw_error_has(c, 2)) fields.field = v(6);
  if (m._tbw_error_has(c, 3)) fields.limit = stringAt(m, m._tbw_error_string(c, 0));
  if (m._tbw_error_has(c, 4)) {
    fields.expectedWidth = v(7);
    fields.actualWidth = v(8);
  }
  if (m._tbw_error_has(c, 5)) fields.firstOccurrence = position(9);
  if (m._tbw_error_has(c, 6)) {
    fields.expected = stringAt(m, m._tbw_error_string(c, 1));
    fields.actual = stringAt(m, m._tbw_error_string(c, 2));
  }
  throw error;
}
export function defaultOptions(): {
  mode: typeof modes[number]; header: typeof headers[number]; ragged: typeof ragged[number]; limits: DefaultLimits;
} {
  return context(undefined, (m, c) => ({
    mode: modes[m._tbw_get_enum(c, 0)]!,
    header: headers[m._tbw_get_enum(c, 1)]!,
    ragged: ragged[m._tbw_get_enum(c, 2)]!,
    limits: Object.fromEntries(limitNames.map((key, i) => [key, m._tbw_get_limit(c, i)])) as unknown as DefaultLimits,
  }));
}

type Handle = { ptr: number; tree: boolean; owner?: Handle; keepAlive?: object };
const finalizer = new FinalizationRegistry<Handle>(h => release(h));
function release(h: Handle): void {
  if (!h.ptr) return;
  if (!h.owner) wasm()._tbw_destroy(h.ptr, Number(h.tree));
  h.ptr = 0;
}
function live(h: Handle): number {
  if (!h.ptr || (h.owner && !h.owner.ptr)) throw new Error('Object is closed');
  return h.ptr;
}
function parse(bytes: Uint8Array, options: Options | undefined, tree: boolean): Handle {
  return context(options, (m, c) => withBytes(m, bytes, p => {
    check(m, c, m._tbw_parse(c, p, bytes.length, Number(tree)));
    return { ptr: m._tbw_handle(c), tree };
  }));
}
function parseFile(): never {
  throw new Error('Filesystem paths are unavailable in the WebAssembly binding; load bytes and call parse()');
}
class Resource {
  protected readonly h: Handle;
  protected constructor(h: Handle) {
    this.h = h;
    finalizer.register(this, h, this);
  }
  close(): void {
    finalizer.unregister(this);
    release(this.h);
  }
}

export class Table extends Resource {
  private constructor(h: Handle) { super(h); }
  static parse(bytes: Uint8Array, options?: Options): Table { return new Table(parse(bytes, options, false)); }
  static parseFile(_path: string, _options?: Options): Table { return parseFile(); }
  /** @internal */
  static view(owner: Handle, keepAlive: object): Table {
    const ptr = wasm()._tbw_view(live(owner));
    return new Table({ ptr, tree: false, owner, keepAlive });
  }
  get rowCount(): bigint { return BigInt(wasm()._tbw_count(live(this.h), 0)); }
  get columnCount(): bigint { return BigInt(wasm()._tbw_count(live(this.h), 1)); }
  get rowCountNumber(): number { return safeNumber(this.rowCount, 'rowCount'); }
  get columnCountNumber(): number { return safeNumber(this.columnCount, 'columnCount'); }
  cellBytes(row: number | bigint, col: number | bigint): Uint8Array | undefined {
    const p = live(this.h), r = index(row, 'row'), column = index(col, 'column');
    if (r < 0 || column < 0) return undefined;
    return context(undefined, (m, c) => m._tbw_cell(c, p, r, column) ? readBytes(m, c, 0) : undefined);
  }
  cellText(row: number | bigint, col: number | bigint): string | undefined {
    const b = this.cellBytes(row, col);
    return b === undefined ? undefined : decoder.decode(b);
  }
  columnNameBytes(col: number | bigint): Uint8Array | undefined {
    const p = live(this.h), column = index(col, 'column');
    if (column < 0) return undefined;
    return context(undefined, (m, c) => m._tbw_name(c, p, column) ? readBytes(m, c, 0) : undefined);
  }
  columnNameText(col: number | bigint): string | undefined {
    const b = this.columnNameBytes(col);
    return b === undefined ? undefined : decoder.decode(b);
  }
  columnIndexBytes(name: Uint8Array): bigint | undefined {
    const p = live(this.h);
    return context(undefined, (m, c) => withBytes(m, name, n =>
      m._tbw_index(c, p, n, name.length) ? BigInt(m._tbw_index_value(c)) : undefined));
  }
  columnIndex(name: string | Uint8Array): bigint | undefined {
    return this.columnIndexBytes(typeof name === 'string' ? encoder.encode(name) : name);
  }
  canonicalBytes(limits?: Limits): Uint8Array { return this.encode({ limits }, true); }
  marshal(options?: Options): Uint8Array { return this.encode(options, false); }
  private encode(options: Options | undefined, canonical: boolean): Uint8Array {
    const p = live(this.h);
    return context(options, (m, c) => {
      check(m, c, m._tbw_encode(c, p, Number(canonical)));
      return readBytes(m, c, 1);
    });
  }
}
export class SourceTree extends Resource {
  private constructor(h: Handle) { super(h); }
  static parse(bytes: Uint8Array, options?: Options): SourceTree { return new SourceTree(parse(bytes, options, true)); }
  static parseFile(_path: string, _options?: Options): SourceTree { return parseFile(); }
  get table(): Table { return Table.view(this.h, this); }
  get hasBOM(): boolean { return !!wasm()._tbw_bom(live(this.h)); }
  get sourceLength(): bigint { return BigInt(wasm()._tbw_source_length(live(this.h))); }
  get sourceLengthNumber(): number { return safeNumber(this.sourceLength, 'sourceLength'); }
  identityBytes(): Uint8Array {
    const p = live(this.h);
    return context(undefined, (m, c) => {
      if (!m._tbw_identity(c, p)) throw new Error('Unable to copy source identity');
      return readBytes(m, c, 1);
    });
  }
  recordSpan(record: number | bigint): SourceSpan | undefined { return this.span(0, record, 0); }
  fieldSpan(record: number | bigint, field: number | bigint): SourceSpan | undefined {
    return this.span(1, record, field);
  }
  cellSpan(row: number | bigint, col: number | bigint): SourceSpan | undefined {
    return this.span(2, row, col);
  }
  private span(kind: number, first: number | bigint, second: number | bigint): SourceSpan | undefined {
    const p = live(this.h), a = index(first, 'index'), b = index(second, 'index');
    if (a < 0 || b < 0) return undefined;
    return context(undefined, (m, c) => m._tbw_span(c, p, kind, a, b)
      ? { byteOffset: m._tbw_span_value(c, 0), byteLength: m._tbw_span_value(c, 1) }
      : undefined);
  }
}
