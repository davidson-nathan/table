export type Mode = 'csv' | 'tsv' | 'auto';
export type HeaderMode = 'absent' | 'present';
export type RaggedPolicy = 'error' | 'pad-empty' | 'truncate';

export interface Limits {
  maxInputBytes?: bigint;
  maxRecords?: bigint;
  maxDataRows?: bigint;
  maxFieldsPerRecord?: bigint;
  maxTotalFields?: bigint;
  maxColumns?: bigint;
  maxHeaderBytes?: bigint;
  maxCellBytes?: bigint;
  maxTotalCellBytes?: bigint;
  maxRetainedSourceBytes?: bigint;
  maxSyntaxMetadataUnits?: bigint;
  maxDiagnostics?: bigint;
  maxDiagnosticBytes?: bigint;
  maxCanonicalOutputBytes?: bigint;
}

export interface DefaultLimits {
  maxInputBytes: bigint;
  maxRecords: bigint;
  maxDataRows: bigint;
  maxFieldsPerRecord: bigint;
  maxTotalFields: bigint;
  maxColumns: bigint;
  maxHeaderBytes: bigint;
  maxCellBytes: bigint;
  maxTotalCellBytes: bigint;
  maxRetainedSourceBytes: bigint;
  maxSyntaxMetadataUnits: bigint;
  maxDiagnostics: bigint;
  maxDiagnosticBytes: bigint;
  maxCanonicalOutputBytes: bigint;
}

export interface Options {
  mode?: Mode;
  header?: HeaderMode;
  ragged?: RaggedPolicy;
  limits?: Limits;
}

export interface Position {
  byteOffset: bigint;
  byteLength: bigint;
  line: bigint;
  column: bigint;
}

export interface SourceSpan {
  byteOffset: bigint;
  byteLength: bigint;
}

export interface TableError extends Error {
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

export const constants: {
  statuses: Record<string, bigint>;
  categories: Record<string, bigint>;
  modes: Record<string, bigint>;
  headers: Record<string, bigint>;
  ragged: Record<string, bigint>;
};

export function abiVersion(): '1.0';
export function defaultOptions(): {
  mode: Mode;
  header: HeaderMode;
  ragged: RaggedPolicy;
  limits: DefaultLimits;
};

export class Table {
  static parse(bytes: Uint8Array, options?: Options): Table;
  static parseFile(filePath: string, options?: Options): Table;
  readonly rowCount: bigint;
  readonly columnCount: bigint;
  readonly rowCountNumber: number;
  readonly columnCountNumber: number;
  cellBytes(row: bigint | number, column: bigint | number): Uint8Array | undefined;
  cellText(row: bigint | number, column: bigint | number): string | undefined;
  columnNameBytes(column: bigint | number): Uint8Array | undefined;
  columnNameText(column: bigint | number): string | undefined;
  columnIndexBytes(name: Uint8Array): bigint | undefined;
  columnIndex(name: string | Uint8Array): bigint | undefined;
  canonicalBytes(limits?: Limits): Uint8Array;
  marshal(options?: Options): Uint8Array;
  close(): void;
}

export class SourceTree {
  static parse(bytes: Uint8Array, options?: Options): SourceTree;
  static parseFile(filePath: string, options?: Options): SourceTree;
  readonly table: Table;
  readonly hasBOM: boolean;
  readonly sourceLength: bigint;
  readonly sourceLengthNumber: number;
  identityBytes(): Uint8Array;
  recordSpan(record: bigint | number): SourceSpan | undefined;
  fieldSpan(record: bigint | number, field: bigint | number): SourceSpan | undefined;
  cellSpan(row: bigint | number, column: bigint | number): SourceSpan | undefined;
  close(): void;
}
