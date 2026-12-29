'use strict';

const fs = require('node:fs');
const path = require('node:path');

const addon = path.resolve(
  process.env.TABLE_JS_ASAN_ADDON || path.join(__dirname, '../../../build/cmake/javascript-asan/table_node.node'),
);
if (!fs.existsSync(addon)) {
  console.error(
    'AddressSanitizer addon unavailable. Build a sanitized addon and set TABLE_JS_ASAN_ADDON.',
  );
  process.exit(1);
}

let runtime = process.env.LD_PRELOAD;
if (!runtime && process.platform === 'linux') {
  try {
    runtime = require('node:child_process')
      .execFileSync('cc', ['-print-file-name=libasan.so'], { encoding: 'utf8' })
      .trim();
  } catch {
    runtime = '';
  }
}
if (process.platform === 'linux' && (!runtime || !fs.existsSync(runtime))) {
  console.error('AddressSanitizer runtime is unavailable; sanitizer tests cannot run.');
  process.exit(1);
}

// Suppress only the known Node runtime OpenSSL initialization leak at exit.
// Leak detection stays enabled and addon leaks remain fatal.
const suppressions = path.join(__dirname, 'lsan-suppressions.txt');
process.env.LSAN_OPTIONS = [process.env.LSAN_OPTIONS, `suppressions=${suppressions}`]
  .filter(Boolean)
  .join(':');

process.env.TABLE_NODE_ADDON = path.resolve(addon);
if (runtime) process.env.LD_PRELOAD = runtime;
require('node:child_process').execFileSync(
  process.execPath,
  ['--test', path.join(__dirname, '../test/lifecycle.test.js')],
  { stdio: 'inherit', env: process.env },
);
