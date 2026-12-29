const path = require('node:path');
const { Table, abiVersion } = require(path.resolve('build/bindings/javascript/lib'));

const options = { mode: 'csv', header: 'present' };
const table = Table.parseFile('docs/examples/input.csv', options);
console.log('abi_version:', abiVersion());
console.log('rows:', table.rowCount, 'columns:', table.columnCount);
console.log('column[2]:', table.columnNameText(2));
console.log('cell[0][2]:', table.cellText(0, 2));
console.log('cell[1][2]:', table.cellText(1, 2) || '<empty>');
console.log('canonical:', JSON.stringify(Buffer.from(table.canonicalBytes()).toString()));
table.close();
