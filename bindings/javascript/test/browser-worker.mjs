import { initTableWasm, Table } from '../lib/portable/index.mjs';
try {
  await initTableWasm();
  const table = Table.parse(new TextEncoder().encode('a,b\n'));
  if (table.cellText(0, 1) !== 'b') throw Error('Unexpected worker table');
  table.close();
  postMessage('PASS');
} catch (error) {
  postMessage('FAIL: ' + error);
}
