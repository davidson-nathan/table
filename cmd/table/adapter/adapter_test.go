package adapter

import (
	"testing"

	table "github.com/davidson-nathan/table/go"

	"table-cli/cmd/table/query"
)

func parseTable(t *testing.T, source string, header table.HeaderMode) *table.Table {
	t.Helper()
	tbl, err := table.Parse([]byte(source), table.Options{
		Mode:   table.ModeCsv,
		Header: header,
		Ragged: table.RaggedError,
		Limits: table.DefaultLimits(),
	})
	if err != nil {
		t.Fatalf("table.Parse(%q) returned %v", source, err)
	}
	return tbl
}

func objectRows(t *testing.T, value any) []*query.Object {
	t.Helper()
	rows, ok := value.([]any)
	if !ok {
		t.Fatalf("rows view has type %T, want []any", value)
	}
	objects := make([]*query.Object, len(rows))
	for index, row := range rows {
		object, ok := row.(*query.Object)
		if !ok {
			t.Fatalf("row %d has type %T, want *query.Object", index, row)
		}
		objects[index] = object
	}
	return objects
}

func TestInputRowsViewWithHeader(t *testing.T) {
	tbl := parseTable(t, "name,age\nAlice,30\nBob,20\n", table.HeaderPresent)
	value, meta := Input(tbl, "rows")

	rows := objectRows(t, value)
	if len(rows) != 2 {
		t.Fatalf("row count = %d, want 2", len(rows))
	}
	if got := rows[0].Keys(); len(got) != 2 || got[0] != "name" || got[1] != "age" {
		t.Fatalf("first row keys = %#v, want [name age]", got)
	}
	if name, _ := rows[0].Get("name"); name != "Alice" {
		t.Fatalf("first row name = %#v", name)
	}
	if age, _ := rows[1].Get("age"); age != "20" {
		t.Fatalf("second row age = %#v", age)
	}
	if !meta.Header || meta.Columns[0] != "name" || meta.Columns[1] != "age" || !meta.HasSource {
		t.Fatalf("unexpected metadata: %+v", meta)
	}
}

func TestInputRowsViewWithoutHeader(t *testing.T) {
	tbl := parseTable(t, "Alice,30\nBob,20\n", table.HeaderAbsent)
	value, meta := Input(tbl, "rows")

	rows, ok := value.([]any)
	if !ok || len(rows) != 2 {
		t.Fatalf("rows view = %#v, want two rows", value)
	}
	first, ok := rows[0].([]any)
	if !ok || len(first) != 2 || first[0] != "Alice" || first[1] != "30" {
		t.Fatalf("first row = %#v, want [Alice 30]", rows[0])
	}
	if meta.Header || len(meta.Columns) != 0 || !meta.HasSource {
		t.Fatalf("unexpected metadata: %+v", meta)
	}
}

func TestInputTableEnvelopeWithHeader(t *testing.T) {
	tbl := parseTable(t, "name,age\nAlice,30\n", table.HeaderPresent)
	value, meta := Input(tbl, "table")

	envelope, ok := value.(*query.Object)
	if !ok {
		t.Fatalf("table view has type %T, want *query.Object", value)
	}
	if got := envelope.Keys(); len(got) != 3 || got[0] != "header" || got[1] != "columns" || got[2] != "rows" {
		t.Fatalf("envelope keys = %#v, want [header columns rows]", got)
	}
	header, _ := envelope.Get("header")
	if header != true {
		t.Fatalf("envelope header = %#v, want true", header)
	}
	columns, _ := envelope.Get("columns")
	columnValues, ok := columns.([]any)
	if !ok || len(columnValues) != 2 || columnValues[0] != "name" || columnValues[1] != "age" {
		t.Fatalf("envelope columns = %#v", columns)
	}
	rows, _ := envelope.Get("rows")
	objectRows(t, rows)
	if !meta.Header || len(meta.Columns) != 2 {
		t.Fatalf("unexpected metadata: %+v", meta)
	}
}

func TestInputTableEnvelopeWithoutHeader(t *testing.T) {
	tbl := parseTable(t, "Alice,30\n", table.HeaderAbsent)
	value, _ := Input(tbl, "table")

	envelope := value.(*query.Object)
	header, _ := envelope.Get("header")
	if header != false {
		t.Fatalf("envelope header = %#v, want false", header)
	}
	columns, _ := envelope.Get("columns")
	columnValues, ok := columns.([]any)
	if !ok || len(columnValues) != 0 {
		t.Fatalf("envelope columns = %#v, want an empty array", columns)
	}
	rows, _ := envelope.Get("rows")
	rowValues, ok := rows.([]any)
	if !ok || len(rowValues) != 1 {
		t.Fatalf("envelope rows = %#v", rows)
	}
	if _, ok := rowValues[0].([]any); !ok {
		t.Fatalf("envelope row has type %T, want []any", rowValues[0])
	}
}

func TestInputEmptyTableKeepsMetadata(t *testing.T) {
	tbl := parseTable(t, "name,age\n", table.HeaderPresent)
	value, meta := Input(tbl, "rows")
	if rows, ok := value.([]any); !ok || len(rows) != 0 {
		t.Fatalf("rows view = %#v, want an empty array", value)
	}
	if !meta.Header || len(meta.Columns) != 2 || meta.Columns[0] != "name" || meta.Columns[1] != "age" {
		t.Fatalf("unexpected metadata: %+v", meta)
	}
}

func TestStringArray(t *testing.T) {
	got := StringArray([]string{"a", "b"}, true)
	if len(got) != 2 || got[0] != "a" || got[1] != "b" {
		t.Fatalf("StringArray with header = %#v", got)
	}
	if got := StringArray([]string{"a", "b"}, false); len(got) != 0 {
		t.Fatalf("StringArray without header = %#v, want an empty array", got)
	}
}
