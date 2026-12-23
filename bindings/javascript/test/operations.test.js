'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');
const { SourceTree, Table, abiVersion } = require('../lib');

const source = new TextEncoder().encode('name,value\nalice,7\n');
const options = { mode: 'csv', header: 'present', ragged: 'error' };

test('ABI version and parsing operations', () => {
  assert.equal(abiVersion(), '1.0');
  const table = Table.parse(source, options);
  try {
    assert.equal(table.rowCount, 1n);
    assert.equal(table.columnCount, 2n);
    assert.equal(table.rowCountNumber, 1);
    assert.equal(table.columnCountNumber, 2);
    assert.equal(table.cellText(0n, 0n), 'alice');
    assert.deepEqual(table.cellBytes(0n, 1n), new Uint8Array([55]));
    assert.equal(table.columnNameText(0n), 'name');
    assert.deepEqual(table.columnNameBytes(1n), new Uint8Array([118, 97, 108, 117, 101]));
    assert.equal(table.columnIndex('value'), 1n);
    assert.equal(table.cellText(5n, 0n), undefined);
    assert.deepEqual(
      table.canonicalBytes(),
      new TextEncoder().encode('name,value\nalice,7\n'),
    );
    assert.deepEqual(table.marshal(options), table.canonicalBytes());
  } finally {
    table.close();
  }
});

test('parse from a file', () => {
  const file = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'table-js-')), 'data.csv');
  fs.writeFileSync(file, source);
  const table = Table.parseFile(file, options);
  try {
    assert.equal(table.cellText(0, 0), 'alice');
  } finally {
    table.close();
    fs.rmSync(path.dirname(file), { recursive: true, force: true });
  }
});

test('source identity and source spans', () => {
  const tree = SourceTree.parse(source, options);
  try {
    assert.deepEqual(tree.identityBytes(), source);
    assert.equal(tree.hasBOM, false);
    assert.equal(tree.sourceLength, BigInt(source.length));
    assert.deepEqual(tree.recordSpan(0), { byteOffset: 0n, byteLength: 11n });
    assert.deepEqual(tree.fieldSpan(0, 0), { byteOffset: 0n, byteLength: 4n });
    assert.deepEqual(tree.cellSpan(0, 0), { byteOffset: 11n, byteLength: 5n });
    assert.equal(tree.recordSpan(99), undefined);
    assert.equal(tree.table.cellText(0n, 1n), '7');
  } finally {
    tree.close();
  }
});

test('text decoding preserves a source U+FEFF after the optional BOM', () => {
  const table = Table.parse(new TextEncoder().encode('\uFEFF\uFEFFalpha\n'), {
    mode: 'csv',
  });
  try {
    assert.equal(table.cellText(0n, 0n), '\uFEFFalpha');
  } finally {
    table.close();
  }
});

