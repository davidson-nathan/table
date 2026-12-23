'use strict';

const assert = require('node:assert/strict');
const test = require('node:test');
const { SourceTree, Table } = require('../lib');

const bytes = new TextEncoder().encode('x\nvalue\n');
const options = { mode: 'csv', header: 'present' };

test('close is idempotent and all table operations reject use after close', () => {
  const table = Table.parse(bytes, options);
  table.close();
  assert.doesNotThrow(() => table.close());
  assert.throws(() => table.rowCount, /closed/);
  assert.throws(() => table.cellBytes(0n, 0n), /closed/);
  assert.throws(() => table.canonicalBytes(), /closed/);
});

test('source tree and borrowed table view reject use after close', () => {
  const tree = SourceTree.parse(bytes, options);
  const view = tree.table;
  assert.equal(view.cellText(0n, 0n), 'value');
  tree.close();
  tree.close();
  assert.throws(() => tree.identityBytes(), /closed/);
  assert.throws(() => view.cellBytes(0n, 0n), /closed/);
  view.close();
});

test('repeated parse failures and close cycles do not publish handles', () => {
  for (let index = 0; index < 100; index += 1) {
    assert.throws(() => Table.parse(new Uint8Array([0x22]), { mode: 'csv' }));
    const table = Table.parse(bytes, options);
    table.close();
    table.close();
  }
});
