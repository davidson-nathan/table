import type { Options, Limits, DefaultLimits, SourceSpan } from '../native.js';
export type { Mode, HeaderMode, RaggedPolicy, Options, Limits, DefaultLimits, Position, SourceSpan, } from '../native.js';
export interface WasmOptions {
    /** Supply the compiled bytes when the runtime cannot fetch file URLs. */
    wasmBinary?: Uint8Array;
    /** Override the URL used to load the WebAssembly binary. */
    locateFile?: (path: string, prefix: string) => string;
}
/** Initialize once before using the synchronous table API. Concurrent calls share initialization. */
export declare function initTableWasm(options?: WasmOptions): Promise<void>;
declare const modes: readonly ['csv', 'tsv', 'auto'];
declare const headers: readonly ['absent', 'present'];
declare const ragged: readonly ['error', 'pad-empty', 'truncate'];
export declare const constants: {
    statuses: Record<string, bigint>;
    categories: Record<string, bigint>;
    modes: Record<string, bigint>;
    headers: Record<string, bigint>;
    ragged: Record<string, bigint>;
};
export declare function abiVersion(): '1.0';
export declare function defaultOptions(): {
    mode: typeof modes[number];
    header: typeof headers[number];
    ragged: typeof ragged[number];
    limits: DefaultLimits;
};
type Handle = {
    ptr: number;
    tree: boolean;
    owner?: Handle;
    keepAlive?: object;
};
declare class Resource {
    protected readonly h: Handle;
    protected constructor(h: Handle);
    close(): void;
}
export declare class Table extends Resource {
    private constructor();
    static parse(bytes: Uint8Array, options?: Options): Table;
    static parseFile(_path: string, _options?: Options): Table;
    get rowCount(): bigint;
    get columnCount(): bigint;
    get rowCountNumber(): number;
    get columnCountNumber(): number;
    cellBytes(row: number | bigint, col: number | bigint): Uint8Array | undefined;
    cellText(row: number | bigint, col: number | bigint): string | undefined;
    columnNameBytes(col: number | bigint): Uint8Array | undefined;
    columnNameText(col: number | bigint): string | undefined;
    columnIndexBytes(name: Uint8Array): bigint | undefined;
    columnIndex(name: string | Uint8Array): bigint | undefined;
    canonicalBytes(limits?: Limits): Uint8Array;
    marshal(options?: Options): Uint8Array;
    private encode;
}
export declare class SourceTree extends Resource {
    private constructor();
    static parse(bytes: Uint8Array, options?: Options): SourceTree;
    static parseFile(_path: string, _options?: Options): SourceTree;
    get table(): Table;
    get hasBOM(): boolean;
    get sourceLength(): bigint;
    get sourceLengthNumber(): number;
    identityBytes(): Uint8Array;
    recordSpan(record: number | bigint): SourceSpan | undefined;
    fieldSpan(record: number | bigint, field: number | bigint): SourceSpan | undefined;
    cellSpan(row: number | bigint, col: number | bigint): SourceSpan | undefined;
    private span;
}
