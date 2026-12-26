// Package adapter converts parsed table documents into query values and
// carries the table metadata that native output needs.
package adapter

import (
	"github.com/davidson-nathan/table/go"

	"table-cli/cmd/table/query"
)

// Metadata describes the table shape a query value was derived from.
type Metadata struct {
	Header    bool
	Columns   []string
	HasSource bool
}

// Input converts a parsed table into the selected query view.
func Input(tbl *table.Table, view string) (any, Metadata) {
	header := tbl.HeaderPresent()
	columns := tbl.ColumnNames()
	rows := rowValues(tbl, header, columns)
	meta := Metadata{Header: header, Columns: columns, HasSource: true}
	if view != "table" {
		return rows, meta
	}
	envelope := query.NewObject()
	envelope.Set("header", header)
	envelope.Set("columns", StringArray(columns, header))
	envelope.Set("rows", rows)
	return envelope, meta
}

func rowValues(tbl *table.Table, header bool, columns []string) []any {
	rows := make([]any, 0, tbl.RowCount())
	for rowIndex := 0; rowIndex < tbl.RowCount(); rowIndex++ {
		row, ok := tbl.Row(rowIndex)
		if !ok {
			continue
		}
		if header {
			object := query.NewObject()
			for columnIndex, name := range columns {
				if columnIndex < len(row) {
					object.Set(name, row[columnIndex])
				}
			}
			rows = append(rows, object)
			continue
		}
		cells := make([]any, len(row))
		for cellIndex, cell := range row {
			cells[cellIndex] = cell
		}
		rows = append(rows, cells)
	}
	return rows
}

// StringArray converts column names to a query array. A headerless table
// exposes an empty columns array.
func StringArray(columns []string, header bool) []any {
	if !header {
		return []any{}
	}
	values := make([]any, len(columns))
	for index, column := range columns {
		values[index] = column
	}
	return values
}
