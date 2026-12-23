'use strict';

const assert = require('node:assert/strict');
const test = require('node:test');
const native = require(
  process.env.TABLE_NODE_ADDON || require('node:path').join(__dirname, '../lib/table_node.node'),
);

test('N-API BigInt transport preserves signed and unsigned 64-bit extrema', () => {
  for (const value of [2n ** 63n, -(2n ** 63n), (2n ** 64n) - 1n]) {
    assert.equal(native._roundTripBigInt(value), value);
  }
});
