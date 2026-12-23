import assert from 'node:assert/strict';

import {
  SourceTree,
  Table,
  TableError,
  type HeaderMode,
  type Limits,
  type Mode,
  type Options,
  type RaggedPolicy,
} from '@nathansan/table';

interface Stats {
  isDirectory(): boolean;
  isFile(): boolean;
}

interface FileSystem {
  readdirSync(path: string): string[];
  statSync(path: string): Stats;
  readFileSync(path: string): Uint8Array;
  readFileSync(path: string, encoding: 'utf8'): string;
}

interface PathModule {
  resolve(...parts: string[]): string;
  join(...parts: string[]): string;
  basename(value: string): string;
}

interface TestContext {
  test(name: string, fn: () => void | Promise<void>): Promise<void>;
}

type TestFunction = (
  name: string,
  fn: (context: TestContext) => void | Promise<void>,
) => void;

const fs = require('node:fs') as FileSystem;
const path = require('node:path') as PathModule;
const test = require('node:test') as TestFunction;

type FixtureMode = 'csv' | 'tsv';
type FixtureCategory = 'canonical' | 'invalid' | 'limits' | 'valid';

interface Fixture {
  mode: FixtureMode;
  category: FixtureCategory;
  stem: string;
  files: Map<string, string>;
  relativePath: string;
}

const fixtureRoot = path.resolve(
  __dirname,
  '../../../../tests/fixtures/spec',
);
const modes = ['csv', 'tsv'] as const;
const categories = ['canonical', 'invalid', 'limits', 'valid'] as const;
const companionSuffixes = [
  '.expected.values',
  '.expected.error',
  '.expected.output',
  '.options',
  '.limits',
] as const;
const limitOptions: Record<string, Extract<keyof Limits, string>> = {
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

function utf8Bytes(value: string): number[] {
  const bytes: number[] = [];
  for (const character of value) {
    const codePoint = character.codePointAt(0);
    if (codePoint === undefined) {
      continue;
    }
    if (codePoint <= 0x7f) {
      bytes.push(codePoint);
    } else if (codePoint <= 0x7ff) {
      bytes.push(0xc0 | (codePoint >> 6), 0x80 | (codePoint & 0x3f));
    } else if (codePoint <= 0xffff) {
      bytes.push(
        0xe0 | (codePoint >> 12),
        0x80 | ((codePoint >> 6) & 0x3f),
        0x80 | (codePoint & 0x3f),
      );
    } else {
      bytes.push(
        0xf0 | (codePoint >> 18),
        0x80 | ((codePoint >> 12) & 0x3f),
        0x80 | ((codePoint >> 6) & 0x3f),
        0x80 | (codePoint & 0x3f),
      );
    }
  }
  return bytes;
}

function bytewiseCompare(left: string, right: string): number {
  const leftBytes = utf8Bytes(left);
  const rightBytes = utf8Bytes(right);
  const length = Math.min(leftBytes.length, rightBytes.length);
  for (let index = 0; index < length; index += 1) {
    const difference = (leftBytes[index] ?? 0) - (rightBytes[index] ?? 0);
    if (difference !== 0) {
      return difference;
    }
  }
  return leftBytes.length - rightBytes.length;
}

function readSortedNames(directory: string): string[] {
  return fs.readdirSync(directory).sort(bytewiseCompare);
}

function assertDirectoriesExactly(
  directory: string,
  expected: readonly string[],
): void {
  const names = readSortedNames(directory);
  assert.deepEqual(names, [...expected].sort(bytewiseCompare), directory);
  for (const name of names) {
    assert.equal(
      fs.statSync(path.join(directory, name)).isDirectory(),
      true,
      `${path.join(directory, name)} must be a directory`,
    );
  }
}

function discoverCases(): Fixture[] {
  assertDirectoriesExactly(fixtureRoot, modes);
  const cases: Fixture[] = [];

  for (const mode of modes) {
    const modePath = path.join(fixtureRoot, mode);
    assertDirectoriesExactly(modePath, categories);

    for (const category of categories) {
      const directory = path.join(modePath, category);
      const entries = readSortedNames(directory);
      const grouped = new Map<string, Fixture>();

      for (const name of entries) {
        const fullPath = path.join(directory, name);
        assert.equal(
          fs.statSync(fullPath).isFile(),
          true,
          `${fullPath} must be a file`,
        );
        const suffix = companionSuffixes.find((candidate) =>
          name.endsWith(candidate),
        );
        const extension = name.endsWith('.csv')
          ? '.csv'
          : name.endsWith('.tsv')
            ? '.tsv'
            : null;
        assert.ok(
          suffix !== undefined || extension !== null,
          `unknown fixture suffix: ${fullPath}`,
        );

        let stem: string;
        if (suffix !== undefined) {
          stem = name.slice(0, -suffix.length);
        } else if (extension !== null) {
          stem = name.slice(0, -extension.length);
        } else {
          throw new Error(`unknown fixture suffix: ${fullPath}`);
        }
        assert.ok(stem.length > 0, `fixture name has an empty stem: ${fullPath}`);

        let fixture = grouped.get(stem);
        if (fixture === undefined) {
          fixture = {
            mode,
            category,
            stem,
            files: new Map<string, string>(),
            relativePath: '',
          };
          grouped.set(stem, fixture);
        }
        const kind = suffix ?? 'source';
        assert.equal(
          fixture.files.has(kind),
          false,
          `duplicate ${kind}: ${fullPath}`,
        );
        if (kind === 'source') {
          assert.equal(
            extension,
            `.${mode}`,
            `${fullPath} has the wrong source extension`,
          );
        }
        fixture.files.set(kind, fullPath);
      }

      for (const fixture of grouped.values()) {
        const required =
          fixture.category === 'valid' || fixture.category === 'canonical'
            ? ['source', '.options', '.expected.values', '.expected.output']
            : fixture.category === 'invalid'
              ? ['source', '.options', '.expected.error']
              : ['source', '.options', '.expected.error', '.limits'];
        assert.deepEqual(
          [...fixture.files.keys()].sort(bytewiseCompare),
          [...required].sort(bytewiseCompare),
          `${mode}/${category}/${fixture.stem} has missing or inapplicable companions`,
        );
        fixture.relativePath = `${mode}/${category}/${path.basename(
          fixturePath(fixture, 'source'),
        )}`;
        cases.push(fixture);
      }
    }
  }

  cases.sort((left, right) =>
    bytewiseCompare(left.relativePath, right.relativePath),
  );
  return cases;
}

function fixturePath(fixture: Fixture, kind: string): string {
  const value = fixture.files.get(kind);
  if (value === undefined) {
    throw new Error(`missing ${kind} for ${fixture.relativePath}`);
  }
  return value;
}

function parseKeyValues(filePath: string): Record<string, string> {
  const lines = fs.readFileSync(filePath, 'utf8').split('\n');
  assert.equal(lines.pop(), '', `${filePath} must end with a newline`);
  const result: Record<string, string> = {};
  for (const line of lines) {
    const separator = line.indexOf('=');
    assert.ok(
      separator > 0,
      `malformed key/value line in ${filePath}: ${line}`,
    );
    const key = line.slice(0, separator);
    assert.equal(
      Object.hasOwn(result, key),
      false,
      `duplicate key in ${filePath}: ${key}`,
    );
    result[key] = line.slice(separator + 1);
  }
  return result;
}

function required(values: Record<string, string>, key: string): string {
  const value = values[key];
  if (value === undefined) {
    throw new Error(`missing ${key}`);
  }
  return value;
}

function isInput(value: string): value is 'bytes' | 'reader' | 'file' {
  return value === 'bytes' || value === 'reader' || value === 'file';
}

function isMode(value: string): value is Mode {
  return value === 'csv' || value === 'tsv' || value === 'auto';
}

function isHeaderMode(value: string): value is HeaderMode {
  return value === 'present' || value === 'absent';
}

function isRaggedPolicy(value: string): value is RaggedPolicy {
  return value === 'error' || value === 'pad-empty' || value === 'truncate';
}

function caseOptions(fixture: Fixture): Options {
  const values = parseKeyValues(fixturePath(fixture, '.options'));
  assert.deepEqual(Object.keys(values), ['input', 'mode', 'header', 'ragged']);

  const input = required(values, 'input');
  if (!isInput(input)) {
    throw new Error(`unknown input: ${input}`);
  }
  const mode = required(values, 'mode');
  if (!isMode(mode)) {
    throw new Error(`unknown mode: ${mode}`);
  }
  const header = required(values, 'header');
  if (!isHeaderMode(header)) {
    throw new Error(`unknown header: ${header}`);
  }
  const ragged = required(values, 'ragged');
  if (!isRaggedPolicy(ragged)) {
    throw new Error(`unknown ragged: ${ragged}`);
  }
  if (mode !== 'auto' && input !== 'file') {
    assert.equal(mode, fixture.mode);
  }

  return {
    mode: mode === 'auto' ? fixture.mode : mode,
    header,
    ragged,
  };
}

function applyLimits(options: Options, fixture: Fixture): Options {
  if (!fixture.files.has('.limits')) {
    return options;
  }
  const limits = parseKeyValues(fixturePath(fixture, '.limits'));
  assert.equal(
    Object.keys(limits).length,
    1,
    'each case must override one limit',
  );
  const entry = Object.entries(limits)[0];
  if (entry === undefined) {
    throw new Error('missing limit entry');
  }
  const [name, value] = entry;
  assert.ok(Object.hasOwn(limitOptions, name), `unknown limit: ${name}`);
  const option = limitOptions[name];
  if (option === undefined) {
    throw new Error(`unknown limit: ${name}`);
  }
  assert.ok(/^[1-9][0-9]*$/.test(value), `invalid limit value: ${value}`);
  const typedLimits: Limits = {};
  typedLimits[option] = BigInt(value);
  return { ...options, limits: typedLimits };
}

function fixtureInput(fixture: Fixture): string {
  return required(parseKeyValues(fixturePath(fixture, '.options')), 'input');
}

function parseTableFixture(
  fixture: Fixture,
  source: Uint8Array,
  options: Options,
): Table {
  if (fixtureInput(fixture) === 'file') {
    return Table.parseFile(fixturePath(fixture, 'source'), options);
  }
  return Table.parse(source, options);
}

function parseTreeFixture(
  fixture: Fixture,
  source: Uint8Array,
  options: Options,
): SourceTree {
  if (fixtureInput(fixture) === 'file') {
    return SourceTree.parseFile(fixturePath(fixture, 'source'), options);
  }
  return SourceTree.parse(source, options);
}

function isStringArray(value: unknown): value is string[] {
  return (
    Array.isArray(value) &&
    value.every((item: unknown) => typeof item === 'string')
  );
}

function requireStringArray(value: unknown, key: string): string[] {
  if (!isStringArray(value)) {
    throw new Error(`expected ${key} to be a string array`);
  }
  return value;
}

function expectedValues(filePath: string): Map<string, unknown> {
  const lines = fs.readFileSync(filePath, 'utf8').trimEnd().split('\n');
  const values = new Map<string, unknown>();
  for (const line of lines) {
    const parts = line.split('\t');
    assert.equal(parts.length, 3, `malformed expected value: ${line}`);
    const kind = parts[0];
    const key = parts[1];
    const payload = parts[2];
    if (kind === undefined || key === undefined || payload === undefined) {
      throw new Error(`malformed expected value: ${line}`);
    }
    assert.equal(kind, 'table');
    assert.equal(
      values.has(key),
      false,
      `duplicate expected path: ${key}`,
    );
    values.set(key, JSON.parse(payload) as unknown);
  }
  return values;
}

function compareTable(
  table: Table,
  expected: Map<string, unknown>,
  options: Options,
): void {
  assert.equal(expected.get('/mode'), options.mode);

  const headerPresent = expected.get('/header_present') === true;
  const columns = requireStringArray(expected.get('/columns'), '/columns');
  const rows = [...expected.entries()]
    .filter(([key]) => /^\/rows\/[0-9]+$/.test(key))
    .sort(([left], [right]) => Number(left.slice(6)) - Number(right.slice(6)))
    .map(([, cells]) => requireStringArray(cells, 'row'));
  const rowWidth = rows.reduce(
    (width, row) => Math.max(width, row.length),
    0,
  );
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
    const cells = rows[row];
    if (cells === undefined) {
      throw new Error(`missing row ${row}`);
    }
    assert.equal(cells.length, expectedWidth, `expected row ${row} width`);
    for (let column = 0; column < cells.length; column += 1) {
      assert.equal(
        table.cellText(BigInt(row), BigInt(column)),
        cells[column],
        `cell ${row},${column}`,
      );
    }
  }
}

function assertBigIntField(
  actual: bigint | undefined,
  expected: Record<string, string>,
  key: string,
): void {
  if (!Object.hasOwn(expected, key)) {
    return;
  }
  const value = expected[key];
  if (value === undefined) {
    throw new Error(`missing expected value for ${key}`);
  }
  assert.equal(actual, BigInt(value), key);
}

function assertErrorMatches(error: TableError, filePath: string): void {
  const expected = parseKeyValues(filePath);
  assert.equal(error.category, required(expected, 'category'));

  assertBigIntField(error.position?.byteOffset, expected, 'byte_offset');
  assertBigIntField(error.position?.byteLength, expected, 'byte_length');
  assertBigIntField(error.position?.line, expected, 'line');
  assertBigIntField(error.position?.column, expected, 'column');
  assertBigIntField(error.record, expected, 'record');
  assertBigIntField(error.field, expected, 'field');
  assertBigIntField(error.expectedWidth, expected, 'expected_width');
  assertBigIntField(error.actualWidth, expected, 'actual_width');
  assertBigIntField(
    error.firstOccurrence?.byteOffset,
    expected,
    'first_byte_offset',
  );
  assertBigIntField(
    error.firstOccurrence?.byteLength,
    expected,
    'first_byte_length',
  );
  assertBigIntField(error.firstOccurrence?.line, expected, 'first_line');
  assertBigIntField(error.firstOccurrence?.column, expected, 'first_column');

  for (const key of ['limit', 'expected', 'actual'] as const) {
    if (Object.hasOwn(expected, key)) {
      assert.equal(error[key], required(expected, key), key);
    }
  }
}

function captureFailure(action: () => unknown): TableError {
  try {
    action();
  } catch (caught: unknown) {
    if (caught instanceof TableError) {
      return caught;
    }
    throw caught;
  }
  throw new Error('expected the fixture operation to fail');
}

function assertBytesEqual(
  actual: Uint8Array,
  expected: Uint8Array,
  message?: string,
): void {
  assert.equal(actual.length, expected.length, message);
  for (let index = 0; index < actual.length; index += 1) {
    assert.equal(actual[index], expected[index], message);
  }
}

function assertLimitError(
  error: TableError,
  fixture: Fixture,
  budget: string,
): void {
  const expectedPath = fixturePath(fixture, '.expected.error');
  assertErrorMatches(error, expectedPath);
  assert.equal(error.category, 'resource-limit');
  assert.equal(error.limit, required(parseKeyValues(expectedPath), 'limit'));
  assert.equal(error.limit, budget);
}

function runInvalidCase(
  fixture: Fixture,
  source: Uint8Array,
  options: Options,
): void {
  let table: Table | undefined;
  const error = captureFailure(() => {
    table = parseTableFixture(fixture, source, options);
    table.close();
    table = undefined;
  });
  assert.equal(table, undefined, 'a failed parse must not publish a table');
  assertErrorMatches(error, fixturePath(fixture, '.expected.error'));
}

function runLimitCase(
  fixture: Fixture,
  source: Uint8Array,
  options: Options,
): void {
  const limits = parseKeyValues(fixturePath(fixture, '.limits'));
  const budget = Object.keys(limits)[0];
  if (budget === undefined) {
    throw new Error('missing limit budget');
  }

  if (budget === 'max_canonical_output_bytes') {
    const table = parseTableFixture(fixture, source, options);
    let error: TableError | undefined;
    try {
      error = captureFailure(() => table.canonicalBytes(options.limits));
    } finally {
      table.close();
    }
    if (error === undefined) {
      throw new Error('expected the canonical output operation to fail');
    }
    assertLimitError(error, fixture, budget);
    return;
  }

  let table: Table | undefined;
  const error = captureFailure(() => {
    if (
      budget === 'max_retained_source_bytes' ||
      budget === 'max_syntax_metadata_units'
    ) {
      const tree = parseTreeFixture(fixture, source, options);
      tree.close();
    } else {
      table = parseTableFixture(fixture, source, options);
      table.close();
      table = undefined;
    }
  });
  assert.equal(table, undefined, 'a failed parse must not publish a table');
  assertLimitError(error, fixture, budget);
}

function runValidCase(
  fixture: Fixture,
  source: Uint8Array,
  options: Options,
): void {
  const table = parseTableFixture(fixture, source, options);
  try {
    const expected = expectedValues(fixturePath(fixture, '.expected.values'));
    compareTable(table, expected, options);
    if (fixture.category === 'canonical') {
      const canonical = table.canonicalBytes();
      const expectedOutput = fs.readFileSync(
        fixturePath(fixture, '.expected.output'),
      );
      assertBytesEqual(canonical, expectedOutput);
      const reparsed = Table.parse(new Uint8Array(canonical), options);
      try {
        compareTable(reparsed, expected, options);
        assertBytesEqual(reparsed.canonicalBytes(), expectedOutput);
      } finally {
        reparsed.close();
      }
    }
  } finally {
    table.close();
  }
}

function runCase(fixture: Fixture): void {
  const options = applyLimits(caseOptions(fixture), fixture);
  const source = fs.readFileSync(fixturePath(fixture, 'source'));

  if (fixture.category === 'invalid') {
    runInvalidCase(fixture, source, options);
    return;
  }
  if (fixture.category === 'limits') {
    runLimitCase(fixture, source, options);
    return;
  }
  runValidCase(fixture, source, options);
}

test('shared specification fixtures', async (context) => {
  const cases = discoverCases();
  const ran: string[] = [];
  for (const fixture of cases) {
    await context.test(fixture.relativePath, () => {
      runCase(fixture);
      ran.push(fixture.relativePath);
    });
  }
  assert.equal(ran.length, cases.length, 'every discovered case must run once');
  assert.equal(new Set(ran).size, cases.length, 'no discovered case may run twice');
  assert.deepEqual(
    ran,
    cases.map((fixture) => fixture.relativePath),
  );
});
