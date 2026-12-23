'use strict';

const path = require('node:path');
const { TextDecoder } = require('node:util');

const native = require(process.env.TABLE_NODE_ADDON || path.join(__dirname, 'table_node.node'));
const decoder = new TextDecoder('utf-8', { ignoreBOM: true, fatal: true });
const finalizer = new FinalizationRegistry((handle) => native._release(handle));

function copyBytes(value) {
  return new Uint8Array(value);
}

function toIndex(value, label) {
  if (typeof value === 'bigint') {
    if (value < 0n) throw new RangeError(`${label} must not be negative`);
    return value;
  }
  if (!Number.isSafeInteger(value) || value < 0) {
    throw new RangeError(`${label} must be a nonnegative safe integer or BigInt`);
  }
  return BigInt(value);
}

function toSafeNumber(value, label) {
  const n = typeof value === 'bigint' ? value : BigInt(value);
  if (n > BigInt(Number.MAX_SAFE_INTEGER)) {
    throw new RangeError(`${label} cannot be represented safely as a number`);
  }
  return Number(n);
}

function text(bytes) {
  return decoder.decode(bytes);
}

function bindHandle(object, handle, owner = null) {
  object._handle = handle;
  object._owner = owner;
  finalizer.register(object, handle, object);
}

function liveHandle(object) {
  if (object._owner !== null && object._owner._handle === null) {
    throw new Error('Owning SourceTree is closed');
  }
  if (object._handle === null) throw new Error('Object is closed');
  return object._handle;
}

class Table {
  constructor(handle, owner = null) {
    bindHandle(this, handle, owner);
  }

  static parse(bytes, options = undefined) {
    return new Table(native._parse(bytes, options));
  }

  static parseFile(filePath, options = undefined) {
    return new Table(native._parseFile(filePath, options));
  }

  get rowCount() {
    return native._tableCount(liveHandle(this), false);
  }

  get columnCount() {
    return native._tableCount(liveHandle(this), true);
  }

  get rowCountNumber() {
    return toSafeNumber(this.rowCount, 'rowCount');
  }

  get columnCountNumber() {
    return toSafeNumber(this.columnCount, 'columnCount');
  }

  cellBytes(row, column) {
    const result = native._cell(
      liveHandle(this),
      toIndex(row, 'row'),
      toIndex(column, 'column'),
    );
    return result === undefined ? undefined : copyBytes(result);
  }

  cellText(row, column) {
    const result = this.cellBytes(row, column);
    return result === undefined ? undefined : text(result);
  }

  columnNameBytes(column) {
    const result = native._columnName(liveHandle(this), toIndex(column, 'column'));
    return result === undefined ? undefined : copyBytes(result);
  }

  columnNameText(column) {
    const result = this.columnNameBytes(column);
    return result === undefined ? undefined : text(result);
  }

  columnIndexBytes(name) {
    return native._columnIndex(liveHandle(this), name);
  }

  columnIndex(name) {
    const bytes = typeof name === 'string' ? new TextEncoder().encode(name) : name;
    return this.columnIndexBytes(bytes);
  }

  canonicalBytes(limits = undefined) {
    return copyBytes(native._canonical(liveHandle(this), limits === undefined ? undefined : { limits }));
  }

  marshal(options = undefined) {
    return copyBytes(native._marshal(liveHandle(this), options));
  }

  close() {
    if (this._handle === null) return;
    finalizer.unregister(this);
    native._release(this._handle);
    this._handle = null;
    this._owner = null;
  }
}

class SourceTree {
  constructor(handle) {
    bindHandle(this, handle);
  }

  static parse(bytes, options = undefined) {
    return new SourceTree(native._parse(bytes, options, true));
  }

  static parseFile(filePath, options = undefined) {
    return new SourceTree(native._parseFile(filePath, options, true));
  }

  get table() {
    return new Table(native._sourceTable(liveHandle(this)), this);
  }

  identityBytes() {
    return copyBytes(native._identity(liveHandle(this)));
  }

  get hasBOM() {
    return native._hasBom(liveHandle(this));
  }

  get sourceLength() {
    return native._sourceLength(liveHandle(this));
  }

  get sourceLengthNumber() {
    return toSafeNumber(this.sourceLength, 'sourceLength');
  }

  recordSpan(record) {
    return native._span(liveHandle(this), 'record', toIndex(record, 'record'));
  }

  fieldSpan(record, field) {
    return native._span(
      liveHandle(this), 'field', toIndex(record, 'record'), toIndex(field, 'field'),
    );
  }

  cellSpan(row, column) {
    return native._span(
      liveHandle(this), 'cell', toIndex(row, 'row'), toIndex(column, 'column'),
    );
  }

  close() {
    if (this._handle === null) return;
    finalizer.unregister(this);
    native._release(this._handle);
    this._handle = null;
  }
}

function abiVersion() {
  return native.abiVersion();
}

const constants = native.constants();
const defaultOptions = () => native._defaultOptions();

module.exports = {
  abiVersion,
  constants,
  defaultOptions,
  Table,
  SourceTree,
};
