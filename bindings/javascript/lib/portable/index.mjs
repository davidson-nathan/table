import { SourceTree as JavaScriptSourceTree, Table as JavaScriptTable, abiVersion as javaScriptAbiVersion, constants as javaScriptConstants, defaultOptions as javaScriptDefaultOptions, } from './backend.mjs';
function collectDetails(fields) {
    const details = [];
    if (fields.position !== undefined) {
        details.push({ kind: 'position', position: fields.position });
    }
    if (fields.record !== undefined) {
        details.push({ kind: 'record', record: fields.record });
    }
    if (fields.field !== undefined) {
        details.push({ kind: 'field', field: fields.field });
    }
    if (fields.limit !== undefined) {
        details.push({ kind: 'limit', limit: fields.limit });
    }
    if (fields.expectedWidth !== undefined && fields.actualWidth !== undefined) {
        details.push({
            kind: 'width',
            expectedWidth: fields.expectedWidth,
            actualWidth: fields.actualWidth,
        });
    }
    if (fields.firstOccurrence !== undefined) {
        details.push({
            kind: 'first-occurrence',
            firstOccurrence: fields.firstOccurrence,
        });
    }
    if (fields.expected !== undefined) {
        details.push({ kind: 'expected', expected: fields.expected });
    }
    if (fields.actual !== undefined) {
        details.push({ kind: 'actual', actual: fields.actual });
    }
    return details;
}
/**
 * A native failure. It carries the ABI status and category names, every
 * available diagnostic value, and a discriminated `details` list.
 */
export class TableError extends Error {
    status;
    category;
    position;
    record;
    field;
    limit;
    expectedWidth;
    actualWidth;
    firstOccurrence;
    expected;
    actual;
    details;
    constructor(message, fields, cause) {
        super(message, { cause });
        this.name = 'TableError';
        this.status = fields.status;
        this.category = fields.category;
        this.position = fields.position;
        this.record = fields.record;
        this.field = fields.field;
        this.limit = fields.limit;
        this.expectedWidth = fields.expectedWidth;
        this.actualWidth = fields.actualWidth;
        this.firstOccurrence = fields.firstOccurrence;
        this.expected = fields.expected;
        this.actual = fields.actual;
        this.details = collectDetails(fields);
    }
    /** Normalize any thrown value into a TableError without losing its cause. */
    static from(cause) {
        if (cause instanceof TableError) {
            return cause;
        }
        const error = cause instanceof Error ? cause : new Error(String(cause));
        const native = error;
        return new TableError(error.message, {
            status: asString(native.status) ?? 'TABLE_ABI_STATUS_ERROR',
            category: asString(native.category) ?? 'unknown',
            position: asPosition(native.position),
            record: asBigInt(native.record),
            field: asBigInt(native.field),
            limit: asString(native.limit),
            expectedWidth: asBigInt(native.expectedWidth),
            actualWidth: asBigInt(native.actualWidth),
            firstOccurrence: asPosition(native.firstOccurrence),
            expected: asString(native.expected),
            actual: asString(native.actual),
        }, cause);
    }
}
function asString(value) {
    return typeof value === 'string' ? value : undefined;
}
function asBigInt(value) {
    return typeof value === 'bigint' ? value : undefined;
}
function asPosition(value) {
    if (typeof value !== 'object' || value === null) {
        return undefined;
    }
    const candidate = value;
    const { byteOffset, byteLength, line, column } = candidate;
    if (typeof byteOffset !== 'bigint' ||
        typeof byteLength !== 'bigint' ||
        typeof line !== 'bigint' ||
        typeof column !== 'bigint') {
        return undefined;
    }
    return { byteOffset, byteLength, line, column };
}
function toBigInt(value, name) {
    if (typeof value === 'bigint') {
        return value;
    }
    if (!Number.isSafeInteger(value)) {
        throw new RangeError(`${name} must be a safe integer or BigInt`);
    }
    return BigInt(value);
}
function toJavaScriptLimits(limits) {
    if (limits === undefined) {
        return undefined;
    }
    const result = {};
    if (limits.maxInputBytes !== undefined) {
        result.maxInputBytes = toBigInt(limits.maxInputBytes, 'maxInputBytes');
    }
    if (limits.maxRecords !== undefined) {
        result.maxRecords = toBigInt(limits.maxRecords, 'maxRecords');
    }
    if (limits.maxDataRows !== undefined) {
        result.maxDataRows = toBigInt(limits.maxDataRows, 'maxDataRows');
    }
    if (limits.maxFieldsPerRecord !== undefined) {
        result.maxFieldsPerRecord = toBigInt(limits.maxFieldsPerRecord, 'maxFieldsPerRecord');
    }
    if (limits.maxTotalFields !== undefined) {
        result.maxTotalFields = toBigInt(limits.maxTotalFields, 'maxTotalFields');
    }
    if (limits.maxColumns !== undefined) {
        result.maxColumns = toBigInt(limits.maxColumns, 'maxColumns');
    }
    if (limits.maxHeaderBytes !== undefined) {
        result.maxHeaderBytes = toBigInt(limits.maxHeaderBytes, 'maxHeaderBytes');
    }
    if (limits.maxCellBytes !== undefined) {
        result.maxCellBytes = toBigInt(limits.maxCellBytes, 'maxCellBytes');
    }
    if (limits.maxTotalCellBytes !== undefined) {
        result.maxTotalCellBytes = toBigInt(limits.maxTotalCellBytes, 'maxTotalCellBytes');
    }
    if (limits.maxRetainedSourceBytes !== undefined) {
        result.maxRetainedSourceBytes = toBigInt(limits.maxRetainedSourceBytes, 'maxRetainedSourceBytes');
    }
    if (limits.maxSyntaxMetadataUnits !== undefined) {
        result.maxSyntaxMetadataUnits = toBigInt(limits.maxSyntaxMetadataUnits, 'maxSyntaxMetadataUnits');
    }
    if (limits.maxDiagnostics !== undefined) {
        result.maxDiagnostics = toBigInt(limits.maxDiagnostics, 'maxDiagnostics');
    }
    if (limits.maxDiagnosticBytes !== undefined) {
        result.maxDiagnosticBytes = toBigInt(limits.maxDiagnosticBytes, 'maxDiagnosticBytes');
    }
    if (limits.maxCanonicalOutputBytes !== undefined) {
        result.maxCanonicalOutputBytes = toBigInt(limits.maxCanonicalOutputBytes, 'maxCanonicalOutputBytes');
    }
    return result;
}
function toJavaScriptOptions(options) {
    if (options === undefined) {
        return undefined;
    }
    const result = {};
    if (options.mode !== undefined) {
        result.mode = options.mode;
    }
    if (options.header !== undefined) {
        result.header = options.header;
    }
    if (options.ragged !== undefined) {
        result.ragged = options.ragged;
    }
    const limits = toJavaScriptLimits(options.limits);
    if (limits !== undefined) {
        result.limits = limits;
    }
    return result;
}
function attempt(operation) {
    try {
        return operation();
    }
    catch (error) {
        throw TableError.from(error);
    }
}
/** A semantic table parsed from bytes or a file. */
export class Table {
    #inner;
    constructor(inner) {
        this.#inner = inner;
    }
    static parse(bytes, options) {
        const nativeOptions = toJavaScriptOptions(options);
        return attempt(() => new Table(JavaScriptTable.parse(bytes, nativeOptions)));
    }
    static parseFile(filePath, options) {
        const nativeOptions = toJavaScriptOptions(options);
        return attempt(() => new Table(JavaScriptTable.parseFile(filePath, nativeOptions)));
    }
    /** @internal */
    static from(inner) {
        return new Table(inner);
    }
    get rowCount() {
        return attempt(() => this.#inner.rowCount);
    }
    get columnCount() {
        return attempt(() => this.#inner.columnCount);
    }
    get rowCountNumber() {
        return attempt(() => this.#inner.rowCountNumber);
    }
    get columnCountNumber() {
        return attempt(() => this.#inner.columnCountNumber);
    }
    cellBytes(row, column) {
        return attempt(() => this.#inner.cellBytes(row, column));
    }
    cellText(row, column) {
        return attempt(() => this.#inner.cellText(row, column));
    }
    columnNameBytes(column) {
        return attempt(() => this.#inner.columnNameBytes(column));
    }
    columnNameText(column) {
        return attempt(() => this.#inner.columnNameText(column));
    }
    columnIndexBytes(name) {
        return attempt(() => this.#inner.columnIndexBytes(name));
    }
    columnIndex(name) {
        return attempt(() => this.#inner.columnIndex(name));
    }
    canonicalBytes(limits) {
        const nativeLimits = toJavaScriptLimits(limits);
        return attempt(() => this.#inner.canonicalBytes(nativeLimits));
    }
    marshal(options) {
        const nativeOptions = toJavaScriptOptions(options);
        return attempt(() => this.#inner.marshal(nativeOptions));
    }
    close() {
        this.#inner.close();
    }
}
/** A lossless source tree parsed from bytes or a file. */
export class SourceTree {
    #inner;
    constructor(inner) {
        this.#inner = inner;
    }
    static parse(bytes, options) {
        const nativeOptions = toJavaScriptOptions(options);
        return attempt(() => new SourceTree(JavaScriptSourceTree.parse(bytes, nativeOptions)));
    }
    static parseFile(filePath, options) {
        const nativeOptions = toJavaScriptOptions(options);
        return attempt(() => new SourceTree(JavaScriptSourceTree.parseFile(filePath, nativeOptions)));
    }
    /** The semantic table view. It stays valid only while this tree is open. */
    get table() {
        return attempt(() => Table.from(this.#inner.table));
    }
    get hasBOM() {
        return attempt(() => this.#inner.hasBOM);
    }
    get sourceLength() {
        return attempt(() => this.#inner.sourceLength);
    }
    get sourceLengthNumber() {
        return attempt(() => this.#inner.sourceLengthNumber);
    }
    identityBytes() {
        return attempt(() => this.#inner.identityBytes());
    }
    recordSpan(record) {
        return attempt(() => this.#inner.recordSpan(record));
    }
    fieldSpan(record, field) {
        return attempt(() => this.#inner.fieldSpan(record, field));
    }
    cellSpan(row, column) {
        return attempt(() => this.#inner.cellSpan(row, column));
    }
    close() {
        this.#inner.close();
    }
}
/** The ABI version consumed by this package. */
export function abiVersion() {
    return javaScriptAbiVersion();
}
/** Every exported ABI constant. */
export const constants = javaScriptConstants;
/** The fully populated C ABI defaults. */
export function defaultOptions() {
    return javaScriptDefaultOptions();
}
export { initTableWasm } from './backend.mjs';
