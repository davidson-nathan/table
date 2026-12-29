import { readFileSync, writeFileSync } from 'node:fs';

const source = new URL('../src/index.ts', import.meta.url);
const destination = new URL('../src/portable/index.mts', import.meta.url);
const api = readFileSync(source, 'utf8').replaceAll("'./native'", "'./backend.mjs'") +
  "\nexport { initTableWasm } from './backend.mjs';\nexport type { WasmOptions } from './backend.mjs';\n";
if (process.argv.includes('--check')) {
  if (readFileSync(destination, 'utf8') !== api) {
    console.error('Portable API is out of date. Run node scripts/sync-wasm-api.mjs.');
    process.exitCode = 1;
  }
} else {
  writeFileSync(destination, api);
}
