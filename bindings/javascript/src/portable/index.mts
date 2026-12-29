import {
  SourceTree as JavaScriptSourceTree,
  Table as JavaScriptTable,
  abiVersion as javaScriptAbiVersion,
  constants as javaScriptConstants,
  defaultOptions as javaScriptDefaultOptions,
} from './backend.mjs';
import type {
  DefaultLimits,
  HeaderMode,
  Limits as JavaScriptLimits,
  Mode,
  Options as JavaScriptOptions,
  Position,
  RaggedPolicy,
  SourceSpan,
} from './backend.mjs';

export type {
  DefaultLimits,
  HeaderMode,
  Mode,
  Position,
  RaggedPolicy,
  SourceSpan,
};

/** A zero-based row, column, record, or field index. */
export type Index = bigint | number;

/**
 * Resource limits. Every field accepts a BigInt or a safe integer number.
 * Fields left unset keep the C ABI defaults.
 */
export type Limits = { [Key in keyof JavaScriptLimits]?: bigint | number };

/** Parser options. Fields left unset keep the C ABI defaults. */
export interface Options {
  mode?: Mode;
  header?: HeaderMode;
  ragged?: RaggedPolicy;
  limits?: Limits;
}

/** The fully populated C ABI defaults. */
export interface DefaultOptions {
  mode: Mode;
  header: HeaderMode;
  ragged: RaggedPolicy;
  limits: DefaultLimits;
}

/** Every exported ABI status, category, mode, header, and ragged constant. */
export interface Constants {
  readonly statuses: Readonly<Record<string, bigint>>;
  readonly categories: Readonly<Record<string, bigint>>;
  readonly modes: Readonly<Record<string, bigint>>;
  readonly headers: Readonly<Record<string, bigint>>;
  readonly ragged: Readonly<Record<string, bigint>>;
}

/**
 * One optional diagnostic carried by a {@link TableError}. The `kind` field
 * discriminates the payload so callers can narrow with a switch.
 */
export type TableErrorDetail =
  | { readonly kind: 'position'; readonly position: Position }
  | { readonly kind: 'record'; readonly record: bigint }
  | { readonly kind: 'field'; readonly field: bigint }
  | { readonly kind: 'limit'; readonly limit: string }
  | {
      readonly kind: 'width';
      readonly expectedWidth: bigint;
      readonly actualWidth: bigint;
    }
  | { readonly kind: 'first-occurrence'; readonly firstOccurrence: Position }
  | { readonly kind: 'expected'; readonly expected: string }
  | { readonly kind: 'actual'; readonly actual: string };

interface TableErrorFields {
  status: string;
  category: string;
  position?: Position;
  record?: bigint;
  field?: bigint;
  limit?: string;
  expectedWidth?: bigint;
  actualWidth?: bigint;
  firstOccurrence?: Position;
  expected?: string;
  actual?: string;
}

function collectDetails(fields: TableErrorFields): readonly TableErrorDetail[] {
  const details: TableErrorDetail[] = [];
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
  readonly status: string;
  readonly category: string;
  readonly position?: Position;
  readonly record?: bigint;
  readonly field?: bigint;
  readonly limit?: string;
  readonly expectedWidth?: bigint;
  readonly actualWidth?: bigint;
  readonly firstOccurrence?: Position;
  readonly expected?: string;
  readonly actual?: string;
  readonly details: readonly TableErrorDetail[];

  private constructor(
    message: string,
    fields: TableErrorFields,
    cause: unknown,
  ) {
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
  static from(cause: unknown): TableError {
    if (cause instanceof TableError) {
      return cause;
    }
    const error = cause instanceof Error ? cause : new Error(String(cause));
    const native = error as Error & {
      status?: unknown;
      category?: unknown;
      position?: unknown;
      record?: unknown;
      field?: unknown;
      limit?: unknown;
      expectedWidth?: unknown;
      actualWidth?: unknown;
      firstOccurrence?: unknown;
      expected?: unknown;
      actual?: unknown;
    };
    return new TableError(
      error.message,
      {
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
      },
      cause,
    );
  }
}

function asString(value: unknown): string | undefined {
  return typeof value === 'string' ? value : undefined;
}

function asBigInt(value: unknown): bigint | undefined {
  return typeof value === 'bigint' ? value : undefined;
}

function asPosition(value: unknown): Position | undefined {
  if (typeof value !== 'object' || value === null) {
    return undefined;
  }
  const candidate = value as Record<string, unknown>;
  const { byteOffset, byteLength, line, column } = candidate;
  if (
    typeof byteOffset !== 'bigint' ||
    typeof byteLength !== 'bigint' ||
    typeof line !== 'bigint' ||
    typeof column !== 'bigint'
  ) {
    return undefined;
  }
  return { byteOffset, byteLength, line, column };
}

function toBigInt(value: bigint | number, name: string): bigint {
  if (typeof value === 'bigint') {
    return value;
  }
  if (!Number.isSafeInteger(value)) {
    throw new RangeError(`${name} must be a safe integer or BigInt`);
  }
  return BigInt(value);
}

function toJavaScriptLimits(
  limits: Limits | undefined,
): JavaScriptLimits | undefined {
  if (limits === undefined) {
    return undefined;
  }
  const result: JavaScriptLimits = {};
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
    result.maxFieldsPerRecord = toBigInt(
      limits.maxFieldsPerRecord,
      'maxFieldsPerRecord',
    );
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
    result.maxTotalCellBytes = toBigInt(
      limits.maxTotalCellBytes,
      'maxTotalCellBytes',
    );
  }
  if (limits.maxRetainedSourceBytes !== undefined) {
    result.maxRetainedSourceBytes = toBigInt(
      limits.maxRetainedSourceBytes,
      'maxRetainedSourceBytes',
    );
  }
  if (limits.maxSyntaxMetadataUnits !== undefined) {
    result.maxSyntaxMetadataUnits = toBigInt(
      limits.maxSyntaxMetadataUnits,
      'maxSyntaxMetadataUnits',
    );
  }
  if (limits.maxDiagnostics !== undefined) {
    result.maxDiagnostics = toBigInt(limits.maxDiagnostics, 'maxDiagnostics');
  }
  if (limits.maxDiagnosticBytes !== undefined) {
    result.maxDiagnosticBytes = toBigInt(
      limits.maxDiagnosticBytes,
      'maxDiagnosticBytes',
    );
  }
  if (limits.maxCanonicalOutputBytes !== undefined) {
    result.maxCanonicalOutputBytes = toBigInt(
      limits.maxCanonicalOutputBytes,
      'maxCanonicalOutputBytes',
    );
  }
  return result;
}

function toJavaScriptOptions(
  options: Options | undefined,
): JavaScriptOptions | undefined {
  if (options === undefined) {
    return undefined;
  }
  const result: JavaScriptOptions = {};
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

function attempt<T>(operation: () => T): T {
  try {
    return operation();
  } catch (error: unknown) {
    throw TableError.from(error);
  }
}

/** A semantic table parsed from bytes or a file. */
export class Table {
  readonly #inner: JavaScriptTable;

  private constructor(inner: JavaScriptTable) {
    this.#inner = inner;
  }

  static parse(bytes: Uint8Array, options?: Options): Table {
    const nativeOptions = toJavaScriptOptions(options);
    return attempt(
      () => new Table(JavaScriptTable.parse(bytes, nativeOptions)),
    );
  }

  static parseFile(filePath: string, options?: Options): Table {
    const nativeOptions = toJavaScriptOptions(options);
    return attempt(
      () => new Table(JavaScriptTable.parseFile(filePath, nativeOptions)),
    );
  }

  /** @internal */
  static from(inner: JavaScriptTable): Table {
    return new Table(inner);
  }

  get rowCount(): bigint {
    return attempt(() => this.#inner.rowCount);
  }

  get columnCount(): bigint {
    return attempt(() => this.#inner.columnCount);
  }

  get rowCountNumber(): number {
    return attempt(() => this.#inner.rowCountNumber);
  }

  get columnCountNumber(): number {
    return attempt(() => this.#inner.columnCountNumber);
  }

  cellBytes(row: Index, column: Index): Uint8Array | undefined {
    return attempt(() => this.#inner.cellBytes(row, column));
  }

  cellText(row: Index, column: Index): string | undefined {
    return attempt(() => this.#inner.cellText(row, column));
  }

  columnNameBytes(column: Index): Uint8Array | undefined {
    return attempt(() => this.#inner.columnNameBytes(column));
  }

  columnNameText(column: Index): string | undefined {
    return attempt(() => this.#inner.columnNameText(column));
  }

  columnIndexBytes(name: Uint8Array): bigint | undefined {
    return attempt(() => this.#inner.columnIndexBytes(name));
  }

  columnIndex(name: string | Uint8Array): bigint | undefined {
    return attempt(() => this.#inner.columnIndex(name));
  }

  canonicalBytes(limits?: Limits): Uint8Array {
    const nativeLimits = toJavaScriptLimits(limits);
    return attempt(() => this.#inner.canonicalBytes(nativeLimits));
  }

  marshal(options?: Options): Uint8Array {
    const nativeOptions = toJavaScriptOptions(options);
    return attempt(() => this.#inner.marshal(nativeOptions));
  }

  close(): void {
    this.#inner.close();
  }
}

/** A lossless source tree parsed from bytes or a file. */
export class SourceTree {
  readonly #inner: JavaScriptSourceTree;

  private constructor(inner: JavaScriptSourceTree) {
    this.#inner = inner;
  }

  static parse(bytes: Uint8Array, options?: Options): SourceTree {
    const nativeOptions = toJavaScriptOptions(options);
    return attempt(
      () => new SourceTree(JavaScriptSourceTree.parse(bytes, nativeOptions)),
    );
  }

  static parseFile(filePath: string, options?: Options): SourceTree {
    const nativeOptions = toJavaScriptOptions(options);
    return attempt(
      () =>
        new SourceTree(JavaScriptSourceTree.parseFile(filePath, nativeOptions)),
    );
  }

  /** The semantic table view. It stays valid only while this tree is open. */
  get table(): Table {
    return attempt(() => Table.from(this.#inner.table));
  }

  get hasBOM(): boolean {
    return attempt(() => this.#inner.hasBOM);
  }

  get sourceLength(): bigint {
    return attempt(() => this.#inner.sourceLength);
  }

  get sourceLengthNumber(): number {
    return attempt(() => this.#inner.sourceLengthNumber);
  }

  identityBytes(): Uint8Array {
    return attempt(() => this.#inner.identityBytes());
  }

  recordSpan(record: Index): SourceSpan | undefined {
    return attempt(() => this.#inner.recordSpan(record));
  }

  fieldSpan(record: Index, field: Index): SourceSpan | undefined {
    return attempt(() => this.#inner.fieldSpan(record, field));
  }

  cellSpan(row: Index, column: Index): SourceSpan | undefined {
    return attempt(() => this.#inner.cellSpan(row, column));
  }

  close(): void {
    this.#inner.close();
  }
}

/** The ABI version consumed by this package. */
export function abiVersion(): '1.0' {
  return javaScriptAbiVersion();
}

/** Every exported ABI constant. */
export const constants: Constants = javaScriptConstants;

/** The fully populated C ABI defaults. */
export function defaultOptions(): DefaultOptions {
  return javaScriptDefaultOptions();
}

export { initTableWasm } from './backend.mjs';
export type { WasmOptions } from './backend.mjs';
