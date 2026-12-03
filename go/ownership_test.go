package table

import (
	"bytes"
	"reflect"
	"testing"
)

func TestSourceTreeIdentitySpansAndMutationIsolation(t *testing.T) {
	input := append([]byte{0xef, 0xbb, 0xbf}, []byte("a,b\r\nx,\"two\r\nlines\"")...)
	opts := DefaultOptions()
	opts.Header = HeaderPresent
	tree, err := ParseLossless(input, opts)
	if err != nil {
		t.Fatal(err)
	}
	if !tree.HasBOM() || tree.SourceLength() != int64(len(input)) {
		t.Fatal("source metadata lost the leading BOM or byte length")
	}
	record, ok := tree.RecordSpan(0)
	if !ok || record.ByteOffset != 3 || record.ByteLength != 5 {
		t.Fatalf("header record span = %#v, %t", record, ok)
	}
	field, ok := tree.FieldSpan(1, 1)
	if !ok || field.ByteOffset != 10 || field.ByteLength != 12 {
		t.Fatalf("multiline field span = %#v, %t", field, ok)
	}
	cell, ok := tree.CellSpan(0, 1)
	if !ok || cell != field {
		t.Fatalf("cell span = %#v, %t, want %#v", cell, ok, field)
	}
	if _, ok := tree.CellSpan(5, 5); ok {
		t.Fatal("invalid cell index returned a source span")
	}
	input[3] = 'z'
	identity := tree.IdentityBytes()
	if !bytes.Equal(identity, append([]byte{0xef, 0xbb, 0xbf}, []byte("a,b\r\nx,\"two\r\nlines\"")...)) {
		t.Fatal("input mutation changed retained source identity")
	}
	identity[3] = 'q'
	if tree.IdentityBytes()[3] != 'a' {
		t.Fatal("identity accessor returned retained storage")
	}
}

func TestTableAccessorsReturnDefensiveCopies(t *testing.T) {
	opts := DefaultOptions()
	opts.Header = HeaderPresent
	opts.Ragged = RaggedPadEmpty
	tbl, err := Parse([]byte("a,b\nx\n"), opts)
	if err != nil {
		t.Fatal(err)
	}
	columns := tbl.ColumnNames()
	columns[0] = "changed"
	row, ok := tbl.Row(0)
	if !ok {
		t.Fatal("row lookup failed")
	}
	row[0] = "changed"
	metadata := tbl.RaggedMetadata()
	metadata.Synthesized[0] = SynthesizedCell{Row: 9, Column: 9}
	if !reflect.DeepEqual(tbl.ColumnNames(), []string{"a", "b"}) {
		t.Fatal("column accessor exposed retained storage")
	}
	if value, ok := tbl.Cell(0, 0); !ok || value != "x" {
		t.Fatal("row accessor exposed retained storage")
	}
	if got := tbl.RaggedMetadata().Synthesized[0]; got != (SynthesizedCell{Row: 0, Column: 1}) {
		t.Fatalf("metadata accessor exposed retained storage: %#v", got)
	}
}

func TestSourceTreeTableViewCannotMutateRetainedTree(t *testing.T) {
	tree, err := ParseLossless([]byte("original\n"), Options{})
	if err != nil {
		t.Fatal(err)
	}
	view := tree.Table()
	if err := Unmarshal([]byte("replacement\n"), view, Options{}); err != nil {
		t.Fatal(err)
	}
	if value, ok := tree.Table().Cell(0, 0); !ok || value != "original" {
		t.Fatal("unmarshal through a returned table view changed the source tree")
	}
}
