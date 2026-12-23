// Intentionally invalid: this fixture must fail type checking because it
// passes a string where a bigint or number index is required.
import { Table } from '@nathansan/table';

declare const table: Table;

table.cellBytes('0', 0n);
