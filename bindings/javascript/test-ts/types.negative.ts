// Verify that a string index is rejected by the type checker.
import { Table } from '@nathansan/table';

declare const table: Table;

// @ts-expect-error String indexes are not supported.
table.cellBytes('0', 0n);
