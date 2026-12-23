'use strict';

const assert = require('node:assert/strict');
const test = require('node:test');
const api = require('..');

test('package root exposes the unified typed-facade runtime API', () => {
  assert.equal(api.abiVersion(), '1.0');
  assert.equal(typeof api.Table, 'function');
  assert.equal(typeof api.SourceTree, 'function');
  assert.equal(typeof api.TableError, 'function');
  assert.equal(typeof api.TableError.from, 'function');
  assert.equal(typeof api.defaultOptions, 'function');
  assert.equal(api.constants.statuses.TABLE_ABI_STATUS_OK, 0n);

  const error = api.TableError.from(new Error('failure'));
  assert.ok(error instanceof api.TableError);
  assert.ok(error instanceof Error);
  assert.equal(error.message, 'failure');
  assert.deepEqual(error.details, []);
});
