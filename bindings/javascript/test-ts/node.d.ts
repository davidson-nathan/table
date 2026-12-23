// Minimal Node.js declarations for this package. No @types/node package is
// installed or downloaded; only the APIs used by the tests are declared here.

declare module 'node:test' {
  export type TestFunction = () => void | Promise<void>;
  export function test(name: string, fn: TestFunction): void;
  export default test;
}

declare module 'node:assert/strict' {
  function assert(value: unknown, message?: string): asserts value;
  namespace assert {
    function ok(value: unknown, message?: string): asserts value;
    function equal(actual: unknown, expected: unknown, message?: string): void;
    function notEqual(
      actual: unknown,
      expected: unknown,
      message?: string,
    ): void;
    function deepEqual(
      actual: unknown,
      expected: unknown,
      message?: string,
    ): void;
    function throws(
      fn: () => unknown,
      expected?:
        | RegExp
        | ErrorConstructor
        | ((error: unknown) => boolean),
      message?: string,
    ): void;
    function doesNotThrow(fn: () => unknown, message?: string): void;
  }
  export = assert;
}

declare module 'node:fs' {
  export function mkdtempSync(prefix: string): string;
  export function writeFileSync(
    path: string,
    data: Uint8Array | string,
  ): void;
  export function rmSync(
    path: string,
    options?: { recursive?: boolean; force?: boolean },
  ): void;
}

declare module 'node:os' {
  export function tmpdir(): string;
}

declare module 'node:path' {
  export function join(...parts: string[]): string;
  export function dirname(value: string): string;
}

declare const __dirname: string;
declare const process: {
  readonly env: Readonly<Record<string, string | undefined>>;
};
declare function require(id: string): unknown;
