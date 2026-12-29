import type { DefaultLimits, HeaderMode, Limits as JavaScriptLimits, Mode, Position, RaggedPolicy, SourceSpan } from './backend.mjs';
export type { DefaultLimits, HeaderMode, Mode, Position, RaggedPolicy, SourceSpan, };
/** A zero-based row, column, record, or field index. */
export type Index = bigint | number;
/**
 * Resource limits. Every field accepts a BigInt or a safe integer number.
 * Fields left unset keep the C ABI defaults.
 */
export type Limits = {
    [Key in keyof JavaScriptLimits]?: bigint | number;
};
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
export type TableErrorDetail = {
    readonly kind: 'position';
    readonly position: Position;
} | {
    readonly kind: 'record';
    readonly record: bigint;
} | {
    readonly kind: 'field';
    readonly field: bigint;
} | {
    readonly kind: 'limit';
    readonly limit: string;
} | {
    readonly kind: 'width';
    readonly expectedWidth: bigint;
    readonly actualWidth: bigint;
} | {
    readonly kind: 'first-occurrence';
    readonly firstOccurrence: Position;
} | {
    readonly kind: 'expected';
    readonly expected: string;
} | {
    readonly kind: 'actual';
    readonly actual: string;
};
/**
 * A native failure. It carries the ABI status and category names, every
 * available diagnostic value, and a discriminated `details` list.
 */
export declare class TableError extends Error {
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
    private constructor();
    /** Normalize any thrown value into a TableError without losing its cause. */
    static from(cause: unknown): TableError;
}
/** A semantic table parsed from bytes or a file. */
export declare class Table {
    #private;
    private constructor();
    static parse(bytes: Uint8Array, options?: Options): Table;
    static parseFile(filePath: string, options?: Options): Table;
    get rowCount(): bigint;
    get columnCount(): bigint;
    get rowCountNumber(): number;
    get columnCountNumber(): number;
    cellBytes(row: Index, column: Index): Uint8Array | undefined;
    cellText(row: Index, column: Index): string | undefined;
    columnNameBytes(column: Index): Uint8Array | undefined;
    columnNameText(column: Index): string | undefined;
    columnIndexBytes(name: Uint8Array): bigint | undefined;
    columnIndex(name: string | Uint8Array): bigint | undefined;
    canonicalBytes(limits?: Limits): Uint8Array;
    marshal(options?: Options): Uint8Array;
    close(): void;
}
/** A lossless source tree parsed from bytes or a file. */
export declare class SourceTree {
    #private;
    private constructor();
    static parse(bytes: Uint8Array, options?: Options): SourceTree;
    static parseFile(filePath: string, options?: Options): SourceTree;
    /** The semantic table view. It stays valid only while this tree is open. */
    get table(): Table;
    get hasBOM(): boolean;
    get sourceLength(): bigint;
    get sourceLengthNumber(): number;
    identityBytes(): Uint8Array;
    recordSpan(record: Index): SourceSpan | undefined;
    fieldSpan(record: Index, field: Index): SourceSpan | undefined;
    cellSpan(row: Index, column: Index): SourceSpan | undefined;
    close(): void;
}
/** The ABI version consumed by this package. */
export declare function abiVersion(): '1.0';
/** Every exported ABI constant. */
export declare const constants: Constants;
/** The fully populated C ABI defaults. */
export declare function defaultOptions(): DefaultOptions;
export { initTableWasm } from './backend.mjs';
export type { WasmOptions } from './backend.mjs';
