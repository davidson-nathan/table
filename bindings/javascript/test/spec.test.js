'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const test = require('node:test');
const wasm = process.env.TABLE_TEST_WASM === '1';
let { SourceTree, Table } = wasm ? {} : require('../lib');
if (wasm) {
  test.before(async () => {
    const portable = await import('../lib/portable/index.mjs');
    const wasmBinary = fs.readFileSync(path.join(__dirname, '../lib/portable/table_wasm.wasm'));
    await portable.initTableWasm({ wasmBinary });
    ({ SourceTree, Table } = portable);
  });
}

const fixtureRoot = path.resolve(__dirname, '../../../tests/fixtures/spec');
const modes = ['csv', 'tsv'];
const categories = ['canonical', 'invalid', 'limits', 'valid'];
const companionSuffixes = [
  '.expected.values',
  '.expected.error',
  '.expected.output',
  '.options',
  '.limits',
];
const limitOptions = {
  max_input_bytes: 'maxInputBytes',
  max_records: 'maxRecords',
  max_data_rows: 'maxDataRows',
  max_fields_per_record: 'maxFieldsPerRecord',
  max_total_fields: 'maxTotalFields',
  max_columns: 'maxColumns',
  max_header_bytes: 'maxHeaderBytes',
  max_cell_bytes: 'maxCellBytes',
  max_total_cell_bytes: 'maxTotalCellBytes',
  max_retained_source_bytes: 'maxRetainedSourceBytes',
  max_syntax_metadata_units: 'maxSyntaxMetadataUnits',
  max_diagnostics: 'maxDiagnostics',
  max_diagnostic_bytes: 'maxDiagnosticBytes',
  max_canonical_output_bytes: 'maxCanonicalOutputBytes',
};

function bytewiseCompare(left, right) {
  return Buffer.compare(Buffer.from(left), Buffer.from(right));
}

function readSortedNames(directory) {
  return fs.readdirSync(directory).sort(bytewiseCompare);
}

function assertDirectoriesExactly(directory, expected) {
  const names = readSortedNames(directory);
  assert.deepEqual(names, [...expected].sort(bytewiseCompare), directory);
  for (const name of names) {
    assert.equal(fs.statSync(path.join(directory, name)).isDirectory(), true,
      `${path.join(directory, name)} must be a directory`);
  }
}

function discoverCases() {
  assertDirectoriesExactly(fixtureRoot, modes);
  const cases = [];

  for (const mode of modes) {
    const modePath = path.join(fixtureRoot, mode);
    assertDirectoriesExactly(modePath, categories);

    for (const category of categories) {
      const directory = path.join(modePath, category);
      const entries = readSortedNames(directory);
      const grouped = new Map();

      for (const name of entries) {
        const fullPath = path.join(directory, name);
        assert.equal(fs.statSync(fullPath).isFile(), true, `${fullPath} must be a file`);
        const suffix = companionSuffixes.find((candidate) => name.endsWith(candidate));
        const extension = name.endsWith('.csv') ? '.csv'
          : name.endsWith('.tsv') ? '.tsv'
            : null;
        assert.ok(suffix || extension, `unknown fixture suffix: ${fullPath}`);

        const stem = suffix ? name.slice(0, -suffix.length) : name.slice(0, -extension.length);
        assert.ok(stem.length > 0, `fixture name has an empty stem: ${fullPath}`);
        let fixture = grouped.get(stem);
        if (!fixture) {
          fixture = { mode, category, stem, files: new Map() };
          grouped.set(stem, fixture);
        }
        const kind = suffix || 'source';
        assert.equal(fixture.files.has(kind), false, `duplicate ${kind}: ${fullPath}`);
        if (kind === 'source') {
          assert.equal(extension, `.${mode}`, `${fullPath} has the wrong source extension`);
        }
        fixture.files.set(kind, fullPath);
      }

      for (const fixture of grouped.values()) {
        const required = category === 'valid' || category === 'canonical'
          ? ['source', '.options', '.expected.values', '.expected.output']
          : category === 'invalid'
            ? ['source', '.options', '.expected.error']
            : ['source', '.options', '.expected.error', '.limits'];
        assert.deepEqual(
          [...fixture.files.keys()].sort(bytewiseCompare),
          [...required].sort(bytewiseCompare),
          `${mode}/${category}/${fixture.stem} has missing or inapplicable companions`,
        );
        fixture.relativePath = `${mode}/${category}/${path.basename(fixture.files.get('source'))}`;
        cases.push(fixture);
      }
    }
  }

  cases.sort((left, right) => bytewiseCompare(left.relativePath, right.relativePath));
  return cases;
}

function parseKeyValues(filePath) {
  const lines = fs.readFileSync(filePath, 'utf8').split('\n');
  assert.equal(lines.pop(), '', `${filePath} must end with a newline`);
  const result = {};
  for (const line of lines) {
    const separator = line.indexOf('=');
    assert.ok(separator > 0, `malformed key/value line in ${filePath}: ${line}`);
    const key = line.slice(0, separator);
    assert.equal(Object.hasOwn(result, key), false, `duplicate key in ${filePath}: ${key}`);
    result[key] = line.slice(separator + 1);
  }
  return result;
}

function caseOptions(fixture) {
  const values = parseKeyValues(fixture.files.get('.options'));
  assert.deepEqual(Object.keys(values), ['input', 'mode', 'header', 'ragged']);
  assert.ok(['bytes', 'reader', 'file'].includes(values.input));
  assert.ok(['csv', 'tsv', 'auto'].includes(values.mode));
  assert.ok(['present', 'absent'].includes(values.header));
  assert.ok(['error', 'pad-empty', 'truncate'].includes(values.ragged));
  if (values.mode !== 'auto' && values.input !== 'file') {
    assert.equal(values.mode, fixture.mode);
  }

  return {
    mode: values.mode === 'auto' ? fixture.mode : values.mode,
    header: values.header,
    ragged: values.ragged,
  };
}

function applyLimits(options, fixture) {
  if (!fixture.files.has('.limits')) return options;
  const limits = parseKeyValues(fixture.files.get('.limits'));
  assert.equal(Object.keys(limits).length, 1, 'each case must override one limit');
  const [[name, value]] = Object.entries(limits);
  assert.ok(Object.hasOwn(limitOptions, name), `unknown limit: ${name}`);
  assert.match(value, /^[1-9][0-9]*$/);
  return {
    ...options,
    limits: { [limitOptions[name]]: BigInt(value) },
  };
}

function parseFixture(fixture, source, options, lossless = false) {
  const parser = lossless ? SourceTree : Table;
  if (!wasm && parseKeyValues(fixture.files.get('.options')).input === 'file') {
    return parser.parseFile(fixture.files.get('source'), options);
  }
  return parser.parse(new Uint8Array(source), options);
}

function expectedValues(filePath) {
  const lines = fs.readFileSync(filePath, 'utf8').trimEnd().split('\n');
  const values = new Map();
  for (const line of lines) {
    const parts = line.split('\t');
    assert.equal(parts.length, 3, `malformed expected value: ${line}`);
    assert.equal(parts[0], 'table');
    assert.equal(values.has(parts[1]), false, `duplicate expected path: ${parts[1]}`);
    values.set(parts[1], JSON.parse(parts[2]));
  }
  return values;
}

function compareTable(table, expected, options) {
  assert.equal(expected.get('/mode'), options.mode);

  const headerPresent = expected.get('/header_present');
  const columns = expected.get('/columns');
  const rows = [...expected.entries()]
    .filter(([key]) => /^\/rows\/[0-9]+$/.test(key))
    .sort(([left], [right]) => Number(left.slice(6)) - Number(right.slice(6)))
    .map(([, cells]) => cells);
  const rowWidth = rows.reduce((width, row) => Math.max(width, row.length), 0);
  const expectedWidth = headerPresent ? columns.length : rowWidth;

  assert.equal(table.columnCount, BigInt(expectedWidth));
  assert.equal(table.rowCount, BigInt(rows.length));
  if (headerPresent) {
    assert.equal(columns.length, expectedWidth);
    for (let column = 0; column < columns.length; column += 1) {
      assert.equal(table.columnNameText(BigInt(column)), columns[column]);
    }
  } else {
    assert.deepEqual(columns, []);
  }
  for (let row = 0; row < rows.length; row += 1) {
    assert.equal(rows[row].length, expectedWidth, `expected row ${row} width`);
    for (let column = 0; column < rows[row].length; column += 1) {
      assert.equal(table.cellText(BigInt(row), BigInt(column)), rows[row][column],
        `cell ${row},${column}`);
    }
  }
}

function assertErrorMatches(error, filePath) {
  const expected = parseKeyValues(filePath);
  assert.equal(typeof error, 'object');
  assert.equal(error.category, expected.category);

  const numericFields = {
    byte_offset: [error.position, 'byteOffset'],
    byte_length: [error.position, 'byteLength'],
    line: [error.position, 'line'],
    column: [error.position, 'column'],
    record: [error, 'record'],
    field: [error, 'field'],
    expected_width: [error, 'expectedWidth'],
    actual_width: [error, 'actualWidth'],
  };
  for (const [key, [object, field]] of Object.entries(numericFields)) {
    if (Object.hasOwn(expected, key)) {
      assert.ok(object, `missing structured error object for ${key}`);
      assert.equal(object[field], BigInt(expected[key]), key);
    }
  }

  const occurrenceFields = {
    first_byte_offset: 'byteOffset',
    first_byte_length: 'byteLength',
    first_line: 'line',
    first_column: 'column',
  };
  for (const [key, field] of Object.entries(occurrenceFields)) {
    if (Object.hasOwn(expected, key)) {
      assert.ok(error.firstOccurrence, `missing first occurrence for ${key}`);
      assert.equal(error.firstOccurrence[field], BigInt(expected[key]), key);
    }
  }
  for (const key of ['limit', 'expected', 'actual']) {
    if (Object.hasOwn(expected, key)) assert.equal(error[key], expected[key], key);
  }
}

function captureFailure(action) {
  let error;
  try {
    action();
  } catch (caught) {
    error = caught;
  }
  assert.ok(error, 'expected the fixture operation to fail');
  return error;
}

function runCase(fixture) {
  const options = applyLimits(caseOptions(fixture), fixture);
  const source = fs.readFileSync(fixture.files.get('source'));
  let table;

  if (fixture.category === 'invalid' || fixture.category === 'limits') {
    if (fixture.category === 'limits') {
      const [budget] = Object.keys(parseKeyValues(fixture.files.get('.limits')));
      if (budget === 'max_canonical_output_bytes') {
        table = parseFixture(fixture, source, options);
        let error;
        try {
          error = captureFailure(() => table.canonicalBytes(options.limits));
        } finally {
          table.close();
          table = undefined;
        }
        assertErrorMatches(error, fixture.files.get('.expected.error'));
        assert.equal(error.category, 'resource-limit');
        assert.equal(error.limit, parseKeyValues(fixture.files.get('.expected.error')).limit);
        assert.equal(error.limit, budget);
        return;
      }

      const error = captureFailure(() => {
        const needsTree = budget === 'max_retained_source_bytes'
          || budget === 'max_syntax_metadata_units';
        if (needsTree) {
          const tree = parseFixture(fixture, source, options, true);
          tree.close();
        } else {
          table = parseFixture(fixture, source, options);
          table.close();
          table = undefined;
        }
      });
      assert.equal(table, undefined, 'a failed parse must not publish a table');
      assertErrorMatches(error, fixture.files.get('.expected.error'));
      assert.equal(error.category, 'resource-limit');
      assert.equal(error.limit, parseKeyValues(fixture.files.get('.expected.error')).limit);
      assert.equal(error.limit, budget);
      return;
    }

    const error = captureFailure(() => {
      table = parseFixture(fixture, source, options);
      table.close();
      table = undefined;
    });
    assert.equal(table, undefined, 'a failed parse must not publish a table');
    assertErrorMatches(error, fixture.files.get('.expected.error'));
    return;
  }

  table = parseFixture(fixture, source, options);
  try {
    const expected = expectedValues(fixture.files.get('.expected.values'));
    compareTable(table, expected, options);
    if (fixture.category === 'canonical') {
      const canonical = table.canonicalBytes();
      const expectedOutput = fs.readFileSync(fixture.files.get('.expected.output'));
      assert.deepEqual(Buffer.from(canonical), expectedOutput);
      const reparsed = Table.parse(new Uint8Array(canonical), options);
      try {
        compareTable(reparsed, expected, options);
        assert.deepEqual(Buffer.from(reparsed.canonicalBytes()), expectedOutput);
      } finally {
        reparsed.close();
      }
    }
  } finally {
    table.close();
  }
}

test('shared specification fixtures', async (t) => {
  const cases = discoverCases();
  const ran = [];
  for (const fixture of cases) {
    await t.test(fixture.relativePath, () => {
      runCase(fixture);
      ran.push(fixture.relativePath);
    });
  }
  assert.equal(ran.length, cases.length, 'every discovered case must run once');
  assert.equal(new Set(ran).size, cases.length, 'no discovered case may run twice');
  assert.deepEqual(ran, cases.map((fixture) => fixture.relativePath));
});
