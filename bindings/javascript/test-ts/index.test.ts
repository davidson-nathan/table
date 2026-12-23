import assert from 'node:assert/strict';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';

import {
  SourceTree,
  Table,
  TableError,
  abiVersion,
  constants,
  defaultOptions,
  type Options,
} from '@nathansan/table';

function encodeAscii(value: string): Uint8Array {
  const bytes = new Uint8Array(value.length);
  for (let index = 0; index < value.length; index += 1) {
    bytes[index] = value.charCodeAt(index);
  }
  return bytes;
}

const source = encodeAscii('name,value\nalice,7\n');
const options: Options = { mode: 'csv', header: 'present', ragged: 'error' };

function isTableError(error: unknown): boolean {
  return error instanceof TableError;
}

test('ABI version, defaults, and constants are exposed', () => {
  assert.equal(abiVersion(), '1.0');

  const defaults = defaultOptions();
  assert.equal(defaults.mode, 'csv');
  assert.equal(defaults.header, 'absent');
  assert.equal(defaults.ragged, 'error');
  assert.equal(typeof defaults.limits.maxInputBytes, 'bigint');

  assert.equal(constants.statuses.TABLE_ABI_STATUS_OK, 0n);
  assert.equal(constants.statuses.TABLE_ABI_STATUS_EOF, 5n);
  assert.equal(constants.categories.TABLE_ABI_CATEGORY_NONE, 0n);
  assert.equal(constants.modes.csv, 0n);
  assert.equal(constants.headers.present, 1n);
  assert.equal(constants.ragged['pad-empty'], 1n);
});

test('Table parse exposes counts, cells, names, lookup, canonical bytes, and marshal', () => {
  const table = Table.parse(source, options);
  try {
    assert.equal(table.rowCount, 1n);
    assert.equal(table.columnCount, 2n);
    assert.equal(table.rowCountNumber, 1);
    assert.equal(table.columnCountNumber, 2);
    assert.equal(table.cellText(0n, 0n), 'alice');
    assert.equal(table.cellText(0, 0), 'alice');
    assert.deepEqual(table.cellBytes(0n, 1n), new Uint8Array([55]));
    assert.equal(table.columnNameText(0n), 'name');
    assert.deepEqual(
      table.columnNameBytes(1n),
      new Uint8Array([118, 97, 108, 117, 101]),
    );
    assert.equal(table.columnIndex('value'), 1n);
    assert.equal(table.columnIndex(encodeAscii('value')), 1n);
    assert.equal(table.cellText(5n, 0n), undefined);
    assert.deepEqual(table.canonicalBytes(), source);
    assert.deepEqual(table.marshal(options), table.canonicalBytes());
  } finally {
    table.close();
  }
});

test('Table parseFile reads the same table from disk', () => {
  const directory = mkdtempSync(join(tmpdir(), 'table-ts-'));
  const file = join(directory, 'data.csv');
  writeFileSync(file, source);
  const table = Table.parseFile(file, options);
  try {
    assert.equal(table.cellText(0, 0), 'alice');
  } finally {
    table.close();
    rmSync(directory, { recursive: true, force: true });
  }
});

test('SourceTree exposes identity, BOM state, lengths, spans, and a table view', () => {
  const tree = SourceTree.parse(source, options);
  try {
    assert.deepEqual(tree.identityBytes(), source);
    assert.equal(tree.hasBOM, false);
    assert.equal(tree.sourceLength, BigInt(source.length));
    assert.equal(tree.sourceLengthNumber, source.length);
    assert.deepEqual(tree.recordSpan(0), { byteOffset: 0n, byteLength: 11n });
    assert.deepEqual(tree.fieldSpan(0, 0), { byteOffset: 0n, byteLength: 4n });
    assert.deepEqual(tree.cellSpan(0, 0), { byteOffset: 11n, byteLength: 5n });
    assert.equal(tree.recordSpan(99), undefined);
    assert.equal(tree.table.cellText(0n, 1n), '7');
  } finally {
    tree.close();
  }
});

test('close is idempotent and wrappers reject use after close', () => {
  const table = Table.parse(source, options);
  table.close();
  assert.doesNotThrow(() => table.close());
  assert.throws(() => table.rowCount, isTableError);
  assert.throws(() => table.cellBytes(0n, 0n), isTableError);
  assert.throws(() => table.canonicalBytes(), isTableError);

  const tree = SourceTree.parse(source, options);
  const view = tree.table;
  tree.close();
  assert.doesNotThrow(() => tree.close());
  assert.throws(() => tree.identityBytes(), isTableError);
  assert.throws(() => view.cellBytes(0n, 0n), isTableError);
  view.close();
});

test('native failures map to TableError with structured details', () => {
  assert.throws(
    () => Table.parse(encodeAscii('a\n"'), { mode: 'csv' }),
    (error: unknown) => {
      if (!(error instanceof TableError)) {
        return false;
      }
      assert.equal(error.status, 'TABLE_ABI_STATUS_ERROR');
      assert.equal(error.category, 'unterminated-quoted-field');
      const position = error.position;
      if (position === undefined) {
        return false;
      }
      assert.equal(typeof position.byteOffset, 'bigint');
      assert.equal(typeof position.line, 'bigint');
      return error.details.some((detail) => detail.kind === 'position');
    },
  );
});

test('UTF-8 text decoding is explicit and fatal', () => {
  assert.throws(
    () => Table.parse(new Uint8Array([0x61, 0x2c, 0xff]), { mode: 'csv' }),
    (error: unknown) =>
      error instanceof TableError && error.category === 'invalid-utf8',
  );
});

test('limits accept signed 64-bit extrema and safe numbers without rounding', () => {
  const table = Table.parse(source, options);
  try {
    assert.doesNotThrow(() =>
      table.canonicalBytes({ maxInputBytes: (2n ** 63n) - 1n }),
    );
    assert.doesNotThrow(() =>
      table.canonicalBytes({ maxInputBytes: Number.MAX_SAFE_INTEGER }),
    );
    assert.throws(
      () => table.canonicalBytes({ maxInputBytes: 2n ** 63n }),
      isTableError,
    );
    assert.throws(
      () => table.canonicalBytes({ maxInputBytes: Number.MAX_SAFE_INTEGER + 1 }),
      RangeError,
    );
  } finally {
    table.close();
  }
});

interface BigIntRoundTripAddon {
  readonly _roundTripBigInt: (value: bigint) => bigint;
}

function loadNativeAddon(): BigIntRoundTripAddon {
  const override = process.env.TABLE_NODE_ADDON;
  const addonPath =
    override !== undefined && override.length > 0
      ? override
      : join(__dirname, '../../lib/table_node.node');
  return require(addonPath) as BigIntRoundTripAddon;
}

test('N-API BigInt transport preserves signed and unsigned 64-bit extrema', () => {
  const native = loadNativeAddon();
  for (const value of [2n ** 63n, -(2n ** 63n), (2n ** 64n) - 1n]) {
    assert.equal(native._roundTripBigInt(value), value);
  }
});
