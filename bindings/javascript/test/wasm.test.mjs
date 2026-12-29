import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import test from 'node:test';
import { initTableWasm, Table, SourceTree, TableError, defaultOptions, constants } from '../lib/portable/index.mjs';

const bytes = text => new TextEncoder().encode(text);
test('initialization is required and concurrent calls share it', async () => {
  assert.throws(() => Table.parse(bytes('a')), /initTableWasm/);
  const wasmBinary = await readFile(new URL('../lib/portable/table_wasm.wasm', import.meta.url));
  const first = initTableWasm({ wasmBinary });
  assert.equal(initTableWasm(), first);
  await first;
  assert.equal(constants.statuses.TABLE_ABI_STATUS_OK, 0n);
  assert.equal(defaultOptions().mode, 'csv');
});

test('portable handles, bytes, spans and diagnostics', () => {
  const input = bytes('\uFEFFname,value\r\nAda,"a,b"\r\n');
  const tree = SourceTree.parse(input, { header: 'present' });
  const table = tree.table;
  assert.equal(tree.hasBOM, true);
  assert.deepEqual(tree.identityBytes(), input);
  assert.equal(table.rowCount, 1n);
  assert.equal(table.columnIndex('value'), 1n);
  assert.equal(table.cellText(0, 1), 'a,b');
  assert.equal(table.cellText(2n ** 64n, 0), undefined);
  assert.equal(typeof tree.cellSpan(0, 1).byteOffset, 'bigint');
  assert.ok(table.canonicalBytes().length);
  tree.close();
  tree.close();
  assert.throws(() => table.cellText(0, 0), /closed/);
  table.close();
  assert.throws(() => Table.parse(bytes('"')), error =>
    error instanceof TableError && error.category === 'unterminated-quoted-field');
  assert.throws(() => Table.parse(bytes('a'), { limits: { maxInputBytes: 1n << 63n } }), TableError);
  assert.throws(() => Table.parse(bytes('a')).cellText(-1, 0), TableError);
  assert.throws(() => Table.parseFile('x'), /load bytes/);
});
