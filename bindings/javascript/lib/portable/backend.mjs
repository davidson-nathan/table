import createModule from './table_wasm.mjs';
let moduleInstance;
let initialization;
/** Initialize once before using the synchronous table API. Concurrent calls share initialization. */
export function initTableWasm(options) {
    if (!initialization) {
        initialization = createModule(options).then(m => { moduleInstance = m; }).catch(error => {
            initialization = undefined;
            throw error;
        });
    }
    return initialization;
}
function wasm() {
    if (!moduleInstance)
        throw new Error('Call and await initTableWasm() before using the WebAssembly binding');
    return moduleInstance;
}
const limitNames = [
    'maxInputBytes', 'maxRecords', 'maxDataRows', 'maxFieldsPerRecord',
    'maxTotalFields', 'maxColumns', 'maxHeaderBytes', 'maxCellBytes',
    'maxTotalCellBytes', 'maxRetainedSourceBytes', 'maxSyntaxMetadataUnits',
    'maxDiagnostics', 'maxDiagnosticBytes', 'maxCanonicalOutputBytes',
];
const modes = ['csv', 'tsv', 'auto'];
const headers = ['absent', 'present'];
const ragged = ['error', 'pad-empty', 'truncate'];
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
const numbered = (names) => Object.fromEntries(names.map((name, i) => [name, BigInt(i)]));
export const constants = {
    statuses: numbered(statuses),
    categories: numbered(categories.map(name => 'TABLE_ABI_CATEGORY_' + name)),
    modes: numbered(modes), headers: numbered(headers), ragged: numbered(ragged),
};
export function abiVersion() { return '1.0'; }
function context(options, fn) {
    const m = wasm();
    const c = m._tbw_new();
    if (!c)
        throw new Error('Unable to allocate WebAssembly context');
    try {
        for (const [field, values, key] of [
            [0, modes, 'mode'], [1, headers, 'header'], [2, ragged, 'ragged'],
        ]) {
            const value = options?.[key];
            if (value !== undefined) {
                const index = values.indexOf(value);
                if (index < 0)
                    throw new TypeError('Invalid ' + key);
                m._tbw_enum(c, field, index);
            }
        }
        limitNames.forEach((key, i) => {
            const value = options?.limits?.[key];
            if (value === undefined)
                return;
            const n = integer(value, key);
            if (n < -(1n << 63n) || n >= (1n << 63n))
                throw new RangeError(key + ' is outside int64 range');
            m._tbw_set_limit(c, i, n);
        });
        return fn(m, c);
    }
    finally {
        m._tbw_free(c);
    }
}
function integer(value, name) {
    if (typeof value === 'bigint')
        return value;
    if (!Number.isSafeInteger(value))
        throw new RangeError(name + ' must be a safe integer or BigInt');
    return BigInt(value);
}
function index(value, name) {
    const n = integer(value, name);
    if (n < 0n)
        throw new RangeError(name + ' must not be negative');
    // size_t is 32 bits in the WebAssembly build. Out-of-range lookups cannot match.
    return n > 0xffffffffn ? -1 : Number(n);
}
function safeNumber(n, name) {
    if (n > BigInt(Number.MAX_SAFE_INTEGER))
        throw new RangeError(name + ' cannot be represented safely as a number');
    return Number(n);
}
function withBytes(m, bytes, fn) {
    if (!(bytes instanceof Uint8Array))
        throw new TypeError('Source must be a Uint8Array');
    const p = m._malloc(Math.max(1, bytes.length));
    if (!p)
        throw new Error('Unable to allocate WebAssembly memory');
    try {
        m.HEAPU8.set(bytes, p);
        return fn(p);
    }
    finally {
        m._free(p);
    }
}
const decoder = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true });
const encoder = new TextEncoder();
function stringAt(m, p) {
    if (!p)
        return undefined;
    let end = p;
    while (end < m.HEAPU8.length && m.HEAPU8[end] !== 0)
        end++;
    return decoder.decode(m.HEAPU8.subarray(p, end));
}
function readBytes(m, c, owned) {
    const p = m._tbw_data(c, owned);
    const length = m._tbw_length(c, owned);
    return length ? m.HEAPU8.slice(p, p + length) : new Uint8Array();
}
function check(m, c, status) {
    if (status === 0)
        return;
    const category = stringAt(m, m._tbw_category(c)) ?? '';
    const name = statuses[status] ?? 'TABLE_ABI_STATUS_UNKNOWN';
    const error = Object.assign(new Error(name + ': ' + category), { status: name, category });
    const fields = error;
    const v = (i) => m._tbw_error_value(c, i);
    const position = (i) => ({
        byteOffset: v(i), byteLength: v(i + 1), line: v(i + 2), column: v(i + 3),
    });
    if (m._tbw_error_has(c, 0))
        fields.position = position(1);
    if (m._tbw_error_has(c, 1))
        fields.record = v(5);
    if (m._tbw_error_has(c, 2))
        fields.field = v(6);
    if (m._tbw_error_has(c, 3))
        fields.limit = stringAt(m, m._tbw_error_string(c, 0));
    if (m._tbw_error_has(c, 4)) {
        fields.expectedWidth = v(7);
        fields.actualWidth = v(8);
    }
    if (m._tbw_error_has(c, 5))
        fields.firstOccurrence = position(9);
    if (m._tbw_error_has(c, 6)) {
        fields.expected = stringAt(m, m._tbw_error_string(c, 1));
        fields.actual = stringAt(m, m._tbw_error_string(c, 2));
    }
    throw error;
}
export function defaultOptions() {
    return context(undefined, (m, c) => ({
        mode: modes[m._tbw_get_enum(c, 0)],
        header: headers[m._tbw_get_enum(c, 1)],
        ragged: ragged[m._tbw_get_enum(c, 2)],
        limits: Object.fromEntries(limitNames.map((key, i) => [key, m._tbw_get_limit(c, i)])),
    }));
}
const finalizer = new FinalizationRegistry(h => release(h));
function release(h) {
    if (!h.ptr)
        return;
    if (!h.owner)
        wasm()._tbw_destroy(h.ptr, Number(h.tree));
    h.ptr = 0;
}
function live(h) {
    if (!h.ptr || (h.owner && !h.owner.ptr))
        throw new Error('Object is closed');
    return h.ptr;
}
function parse(bytes, options, tree) {
    return context(options, (m, c) => withBytes(m, bytes, p => {
        check(m, c, m._tbw_parse(c, p, bytes.length, Number(tree)));
        return { ptr: m._tbw_handle(c), tree };
    }));
}
function parseFile() {
    throw new Error('Filesystem paths are unavailable in the WebAssembly binding; load bytes and call parse()');
}
class Resource {
    h;
    constructor(h) {
        this.h = h;
        finalizer.register(this, h, this);
    }
    close() {
        finalizer.unregister(this);
        release(this.h);
    }
}
export class Table extends Resource {
    constructor(h) { super(h); }
    static parse(bytes, options) { return new Table(parse(bytes, options, false)); }
    static parseFile(_path, _options) { return parseFile(); }
    /** @internal */
    static view(owner, keepAlive) {
        const ptr = wasm()._tbw_view(live(owner));
        return new Table({ ptr, tree: false, owner, keepAlive });
    }
    get rowCount() { return BigInt(wasm()._tbw_count(live(this.h), 0)); }
    get columnCount() { return BigInt(wasm()._tbw_count(live(this.h), 1)); }
    get rowCountNumber() { return safeNumber(this.rowCount, 'rowCount'); }
    get columnCountNumber() { return safeNumber(this.columnCount, 'columnCount'); }
    cellBytes(row, col) {
        const p = live(this.h), r = index(row, 'row'), column = index(col, 'column');
        if (r < 0 || column < 0)
            return undefined;
        return context(undefined, (m, c) => m._tbw_cell(c, p, r, column) ? readBytes(m, c, 0) : undefined);
    }
    cellText(row, col) {
        const b = this.cellBytes(row, col);
        return b === undefined ? undefined : decoder.decode(b);
    }
    columnNameBytes(col) {
        const p = live(this.h), column = index(col, 'column');
        if (column < 0)
            return undefined;
        return context(undefined, (m, c) => m._tbw_name(c, p, column) ? readBytes(m, c, 0) : undefined);
    }
    columnNameText(col) {
        const b = this.columnNameBytes(col);
        return b === undefined ? undefined : decoder.decode(b);
    }
    columnIndexBytes(name) {
        const p = live(this.h);
        return context(undefined, (m, c) => withBytes(m, name, n => m._tbw_index(c, p, n, name.length) ? BigInt(m._tbw_index_value(c)) : undefined));
    }
    columnIndex(name) {
        return this.columnIndexBytes(typeof name === 'string' ? encoder.encode(name) : name);
    }
    canonicalBytes(limits) { return this.encode({ limits }, true); }
    marshal(options) { return this.encode(options, false); }
    encode(options, canonical) {
        const p = live(this.h);
        return context(options, (m, c) => {
            check(m, c, m._tbw_encode(c, p, Number(canonical)));
            return readBytes(m, c, 1);
        });
    }
}
export class SourceTree extends Resource {
    constructor(h) { super(h); }
    static parse(bytes, options) { return new SourceTree(parse(bytes, options, true)); }
    static parseFile(_path, _options) { return parseFile(); }
    get table() { return Table.view(this.h, this); }
    get hasBOM() { return !!wasm()._tbw_bom(live(this.h)); }
    get sourceLength() { return BigInt(wasm()._tbw_source_length(live(this.h))); }
    get sourceLengthNumber() { return safeNumber(this.sourceLength, 'sourceLength'); }
    identityBytes() {
        const p = live(this.h);
        return context(undefined, (m, c) => {
            if (!m._tbw_identity(c, p))
                throw new Error('Unable to copy source identity');
            return readBytes(m, c, 1);
        });
    }
    recordSpan(record) { return this.span(0, record, 0); }
    fieldSpan(record, field) {
        return this.span(1, record, field);
    }
    cellSpan(row, col) {
        return this.span(2, row, col);
    }
    span(kind, first, second) {
        const p = live(this.h), a = index(first, 'index'), b = index(second, 'index');
        if (a < 0 || b < 0)
            return undefined;
        return context(undefined, (m, c) => m._tbw_span(c, p, kind, a, b)
            ? { byteOffset: m._tbw_span_value(c, 0), byteLength: m._tbw_span_value(c, 1) }
            : undefined);
    }
}
