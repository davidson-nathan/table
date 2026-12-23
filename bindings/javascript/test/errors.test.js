'use strict';

const assert = require('node:assert/strict');
const test = require('node:test');
const { Table, constants } = require('../lib');

test('exports each status and category constant', () => {
  assert.deepEqual(Object.keys(constants.statuses), [
    'TABLE_ABI_STATUS_OK',
    'TABLE_ABI_STATUS_INVALID_ARGUMENT',
    'TABLE_ABI_STATUS_ERROR',
    'TABLE_ABI_STATUS_NO_MEMORY',
    'TABLE_ABI_STATUS_IO_FAILURE',
    'TABLE_ABI_STATUS_EOF',
  ]);
  assert.deepEqual(Object.keys(constants.categories), [
    'TABLE_ABI_CATEGORY_NONE',
    'TABLE_ABI_CATEGORY_INVALID_UTF8',
    'TABLE_ABI_CATEGORY_INVALID_MODE',
    'TABLE_ABI_CATEGORY_UNEXPECTED_TOKEN',
    'TABLE_ABI_CATEGORY_INVALID_QUOTE',
    'TABLE_ABI_CATEGORY_UNTERMINATED_QUOTED_FIELD',
    'TABLE_ABI_CATEGORY_INVALID_CONTROL',
    'TABLE_ABI_CATEGORY_INVALID_RECORD',
    'TABLE_ABI_CATEGORY_INVALID_HEADER',
    'TABLE_ABI_CATEGORY_DUPLICATE_COLUMN',
    'TABLE_ABI_CATEGORY_INVALID_ROW_WIDTH',
    'TABLE_ABI_CATEGORY_RESOURCE_LIMIT',
    'TABLE_ABI_CATEGORY_UNSUPPORTED_REPRESENTATION',
    'TABLE_ABI_CATEGORY_IO_FAILURE',
    'TABLE_ABI_CATEGORY_OUTPUT_FAILURE',
  ]);
  assert.deepEqual(Object.values(constants.statuses), [0n, 1n, 2n, 3n, 4n, 5n]);
  assert.deepEqual(
    Object.values(constants.categories),
    Array.from({ length: 15 }, (_, index) => BigInt(index)),
  );
});

test('native parser failures retain structured status and diagnostic details', () => {
  assert.throws(
    () => Table.parse(new TextEncoder().encode('a\n"'), { mode: 'csv' }),
    (error) => {
      assert.equal(error.status, 'TABLE_ABI_STATUS_ERROR');
      assert.equal(error.category, 'unterminated-quoted-field');
      assert.equal(typeof error.position.byteOffset, 'bigint');
      assert.equal(typeof error.position.line, 'bigint');
      return true;
    },
  );
});

test('UTF-8 text decoding is explicit and fatal', () => {
  assert.throws(
    () => Table.parse(new Uint8Array([0x61, 0x2c, 0xff]), { mode: 'csv' }),
    (error) => error.category === 'invalid-utf8',
  );
});
