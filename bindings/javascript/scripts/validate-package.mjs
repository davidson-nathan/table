import { existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

const root = new URL('../', import.meta.url);
const libraries = { linux: 'lib/libtable_abi.so', darwin: 'lib/libtable_abi.dylib' };
const library = libraries[process.platform];
if (!library) throw new Error(`Unsupported package platform: ${process.platform}`);
for (const file of [
  'lib/index.js', 'lib/index.d.ts', 'lib/native.js', 'lib/native.d.ts',
  'lib/table_node.node', 'lib/portable/index.mjs', 'lib/portable/index.d.mts',
  'lib/portable/backend.mjs', 'lib/portable/table_wasm.mjs',
  'lib/portable/table_wasm.wasm', library,
]) {
  if (!existsSync(fileURLToPath(new URL(file, root)))) {
    throw new Error(`Missing package artifact: ${file}. Build with make build-bindings-javascript and pack build/bindings/javascript.`);
  }
}
