import { spawnSync } from 'node:child_process';
const result = spawnSync(process.execPath, ['--test', 'test/wasm.test.mjs', 'test/spec.test.js'], {
  stdio: 'inherit',
  env: { ...process.env, TABLE_TEST_WASM: '1' },
});
if (result.error) throw result.error;
process.exitCode = result.status ?? 1;
