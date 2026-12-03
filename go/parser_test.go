package table

import (
	"bytes"
	"errors"
	"io"
	"os"
	"path/filepath"
	"reflect"
	"testing"
)

func TestParseHeadersQuotedRecordsAndCanonicalValues(t *testing.T) {
	input := []byte("name,value\r\nalpha,\"line one\r\nline two\"\r\n")
	opts := DefaultOptions()
	opts.Header = HeaderPresent
	tbl, err := Parse(input, opts)
	if err != nil {
		t.Fatal(err)
	}
	if tbl.Mode() != ModeCsv || !tbl.HeaderPresent() || tbl.ColumnCount() != 2 || tbl.RowCount() != 1 {
		t.Fatal("parsed table shape differs from the source")
	}
	if got, want := tbl.ColumnNames(), []string{"name", "value"}; !reflect.DeepEqual(got, want) {
		t.Fatalf("columns = %#v, want %#v", got, want)
	}
	if got, want := tbl.Row(0); !want || !reflect.DeepEqual(got, []string{"alpha", "line one\nline two"}) {
		t.Fatalf("row = %#v, %t", got, want)
	}
	if index, ok := tbl.ColumnIndex("value"); !ok || index != 1 {
		t.Fatalf("unexpected column index: %d, %t", index, ok)
	}
	canonical, err := tbl.CanonicalBytes(Limits{})
	if err != nil {
		t.Fatal(err)
	}
	if got, want := string(canonical), "name,value\nalpha,\"line one\nline two\"\n"; got != want {
		t.Fatalf("canonical bytes = %q, want %q", got, want)
	}
	reparsed, err := Parse(canonical, opts)
	if err != nil || !tbl.EqualFormat(reparsed) {
		t.Fatalf("canonical reparse failed: %v", err)
	}
}

func TestParseRaggedRecoveryMetadata(t *testing.T) {
	opts := DefaultOptions()
	opts.Header = HeaderPresent
	opts.Ragged = RaggedPadEmpty
	tbl, err := Parse([]byte("left,right\nx\n"), opts)
	if err != nil {
		t.Fatal(err)
	}
	if got, ok := tbl.Row(0); !ok || !reflect.DeepEqual(got, []string{"x", ""}) {
		t.Fatalf("padded row = %#v, %t", got, ok)
	}
	metadata := tbl.RaggedMetadata()
	if !reflect.DeepEqual(metadata.Synthesized, []SynthesizedCell{{Row: 0, Column: 1}}) || len(metadata.Discarded) != 0 {
		t.Fatalf("unexpected padding metadata: %#v", metadata)
	}
	canonical, err := tbl.CanonicalBytes(Limits{})
	if err != nil || string(canonical) != "left,right\nx,\n" {
		t.Fatalf("padded canonical bytes = %q, %v", canonical, err)
	}
	reparsed, err := Parse(canonical, opts)
	if err != nil || !tbl.EqualContent(reparsed) || len(reparsed.RaggedMetadata().Synthesized) != 0 {
		t.Fatalf("padded canonical reparse failed: %v", err)
	}

	opts.Ragged = RaggedTruncate
	truncated, err := Parse([]byte("left,right\nx,y,z\n"), opts)
	if err != nil {
		t.Fatal(err)
	}
	metadata = truncated.RaggedMetadata()
	if !reflect.DeepEqual(metadata.Discarded, []DiscardedField{{Row: 0, Column: 2, SourceField: 2}}) {
		t.Fatalf("unexpected truncation metadata: %#v", metadata)
	}
}

func TestParseAndLosslessErrorPositions(t *testing.T) {
	invalidUTF8 := []byte{'a', ',', 0xff}
	_, err := Parse(invalidUTF8, Options{})
	checkDiagnostic(t, err, CategoryInvalidUTF8, Position{ByteOffset: 2, ByteLength: 1, Line: 1, Column: 3}, 0, 1)

	_, err = Parse([]byte("a,\rX"), Options{})
	checkDiagnostic(t, err, CategoryInvalidRecord, Position{ByteOffset: 2, ByteLength: 1, Line: 1, Column: 3}, 0, 1)

	opts := DefaultOptions()
	opts.Header = HeaderPresent
	_, err = Parse([]byte("é,é\n"), opts)
	structured := asTableError(err)
	if structured == nil || structured.Category() != CategoryDuplicateColumn {
		t.Fatalf("duplicate header error = %v", err)
	}
	position, ok := structured.Position()
	if !ok || position != (Position{ByteOffset: 3, ByteLength: 2, Line: 1, Column: 3}) {
		t.Fatalf("duplicate position = %#v, %t", position, ok)
	}
	first, ok := structured.FirstOccurrence()
	if !ok || first != (Position{ByteOffset: 0, ByteLength: 2, Line: 1, Column: 1}) {
		t.Fatalf("first occurrence = %#v, %t", first, ok)
	}
}

func TestParseRejectsGrammarAndPublishesNoPartialValue(t *testing.T) {
	for _, test := range []struct {
		input string
		want  ErrorCategory
	}{
		{"\n", CategoryInvalidRecord},
		{"a\n\n", CategoryInvalidRecord},
		{"a\rb", CategoryInvalidRecord},
		{"a\"b", CategoryInvalidQuote},
		{"\"a\"b", CategoryInvalidQuote},
		{"\"open", CategoryUnterminatedQuotedField},
		{"a,\x00", CategoryInvalidControl},
	} {
		tbl, err := Parse([]byte(test.input), Options{})
		assertErrorCategory(t, err, test.want)
		if tbl != nil {
			t.Fatal("failed parsing published a table")
		}
	}
}

func TestEmptyInputAndLeadingBOM(t *testing.T) {
	opts := DefaultOptions()
	opts.Header = HeaderPresent
	tbl, err := Parse([]byte{0xef, 0xbb, 0xbf}, opts)
	if err != nil || tbl.HeaderPresent() || tbl.ColumnCount() != 0 || tbl.RowCount() != 0 {
		t.Fatalf("BOM-only input result = %#v, %v", tbl, err)
	}
	canonical, err := tbl.CanonicalBytes(Limits{})
	if err != nil || len(canonical) != 0 {
		t.Fatalf("empty canonical output = %v, %v", canonical, err)
	}

	value := "\ufefffirst"
	withBOMValue, err := Parse([]byte("\""+value+"\"\n"), Options{})
	if err != nil {
		t.Fatal(err)
	}
	canonical, err = withBOMValue.CanonicalBytes(Limits{})
	if err != nil || string(canonical) != "\""+value+"\"\n" {
		t.Fatalf("leading semantic BOM canonical output = %q, %v", canonical, err)
	}
}

func TestTSVDelimiterAndQuotedTab(t *testing.T) {
	opts := DefaultOptions()
	opts.Mode = ModeTsv
	tbl, err := Parse([]byte("left\t\"middle\tcell\"\tcomma,value\n"), opts)
	if err != nil {
		t.Fatal(err)
	}
	if got, ok := tbl.Row(0); !ok || !reflect.DeepEqual(got, []string{"left", "middle\tcell", "comma,value"}) {
		t.Fatalf("TSV row = %#v, %t", got, ok)
	}
	canonical, err := tbl.CanonicalBytes(Limits{})
	if err != nil || string(canonical) != "left\t\"middle\tcell\"\tcomma,value\n" {
		t.Fatalf("TSV canonical output = %q, %v", canonical, err)
	}
	_, err = Parse([]byte("a\tb\n"), Options{})
	assertErrorCategory(t, err, CategoryInvalidControl)
}

func TestParseModesFilesAndReaders(t *testing.T) {
	directory := t.TempDir()
	path := filepath.Join(directory, "data.TSV")
	if err := os.WriteFile(path, []byte("a\tb\n"), 0600); err != nil {
		t.Fatal(err)
	}
	opts := DefaultOptions()
	opts.Mode = ModeAuto
	tbl, err := ParseFile(path, opts)
	if err != nil || tbl.Mode() != ModeTsv {
		t.Fatalf("auto file parse = %#v, %v", tbl, err)
	}

	unknown := filepath.Join(directory, "missing.data")
	_, err = ParseFile(unknown, opts)
	assertErrorCategory(t, err, CategoryInvalidMode)

	_, err = ParseReader(bytes.NewReader([]byte("a\n")), Options{})
	if err != nil {
		t.Fatal(err)
	}
	_, err = ParseReader(nil, Options{})
	assertErrorCategory(t, err, CategoryIOFailure)
	_, err = ParseReader(failingReader{}, Options{})
	assertErrorCategory(t, err, CategoryIOFailure)
	large := append([]byte{0}, make([]byte, 1<<20)...)
	reader := &countingReader{data: large}
	_, err = ParseReader(reader, Options{})
	assertErrorCategory(t, err, CategoryInvalidControl)
	if reader.readBytes >= len(large) {
		t.Fatal("reader parsing drained input after an earlier source error")
	}
}

func TestLosslessReaderAndFileEntryPoints(t *testing.T) {
	input := append([]byte{0xef, 0xbb, 0xbf}, []byte("left\tright\r\nx\t\"two\r\nlines\"")...)
	options := DefaultOptions()
	options.Mode = ModeTsv
	options.Header = HeaderPresent

	fromBytes, err := ParseLossless(input, options)
	if err != nil {
		t.Fatal(err)
	}
	fromReader, err := ParseReaderLossless(bytes.NewReader(input), options)
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(fromReader.IdentityBytes(), input) || !fromBytes.Table().EqualFull(fromReader.Table()) {
		t.Fatal("reader lossless parsing differs from byte parsing")
	}

	path := filepath.Join(t.TempDir(), "data.CSV")
	if err := os.WriteFile(path, input, 0600); err != nil {
		t.Fatal(err)
	}
	fromFile, err := ParseFileLossless(path, options)
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(fromFile.IdentityBytes(), input) || !fromBytes.Table().EqualFull(fromFile.Table()) {
		t.Fatal("explicit TSV mode did not override the file extension losslessly")
	}
	if fromFile.Table().Mode() != ModeTsv {
		t.Fatal("file parse did not retain its explicit concrete mode")
	}
}

func TestLosslessTreeMapsRecordAndFieldBoundaries(t *testing.T) {
	input := []byte("a,b\r\nx,\"y\r\nz\"")
	options := DefaultOptions()
	options.Header = HeaderPresent
	tree, err := ParseLossless(input, options)
	if err != nil {
		t.Fatal(err)
	}
	if span, ok := tree.RecordSpan(0); !ok || span != (SourceSpan{ByteOffset: 0, ByteLength: 5}) {
		t.Fatalf("header record span = %#v, %t", span, ok)
	}
	if span, ok := tree.RecordSpan(1); !ok || span != (SourceSpan{ByteOffset: 5, ByteLength: 8}) {
		t.Fatalf("data record span = %#v, %t", span, ok)
	}
	if span, ok := tree.FieldSpan(1, 1); !ok || span != (SourceSpan{ByteOffset: 7, ByteLength: 6}) {
		t.Fatalf("multiline field span = %#v, %t", span, ok)
	}
	if span, ok := tree.CellSpan(0, 1); !ok || span != (SourceSpan{ByteOffset: 7, ByteLength: 6}) {
		t.Fatalf("semantic cell span = %#v, %t", span, ok)
	}
	if _, ok := tree.RecordSpan(2); ok {
		t.Fatal("out-of-range source record returned a span")
	}
	if _, ok := tree.FieldSpan(1, 2); ok {
		t.Fatal("out-of-range source field returned a span")
	}
}

func TestInputAndDiagnosticLimits(t *testing.T) {
	opts := DefaultOptions()
	opts.Limits.MaxInputBytes = 2
	_, err := Parse([]byte("abc\n"), opts)
	assertResourceLimit(t, err, "max_input_bytes")
	_, err = ParseReader(bytes.NewReader([]byte("a\n")), opts)
	if err != nil {
		t.Fatalf("exact reader input boundary was rejected: %v", err)
	}
	_, err = ParseReader(bytes.NewReader([]byte("abc\n")), opts)
	assertResourceLimit(t, err, "max_input_bytes")

	opts = DefaultOptions()
	opts.Limits.MaxDiagnosticBytes = 1
	_, err = Parse([]byte("\x00"), opts)
	assertResourceLimit(t, err, "max_diagnostic_bytes")

	opts = DefaultOptions()
	opts.Limits.MaxCellBytes = 1
	_, err = Parse([]byte("é\n"), opts)
	assertResourceLimit(t, err, "max_cell_bytes")
}

func TestMarshalModeAndOutputLimit(t *testing.T) {
	tbl, err := Parse([]byte("one\n"), Options{})
	if err != nil {
		t.Fatal(err)
	}
	_, err = Marshal(tbl, Options{Mode: ModeTsv})
	assertErrorCategory(t, err, CategoryInvalidMode)
	_, err = Marshal(tbl, Options{Mode: ModeCsv, Limits: Limits{MaxCanonicalOutputBytes: 1}})
	assertResourceLimit(t, err, "max_canonical_output_bytes")
	_, err = Marshal(nil, Options{Mode: ModeCsv})
	assertErrorCategory(t, err, CategoryUnsupportedRepresentation)
}

func TestUnmarshalIsAtomic(t *testing.T) {
	old, err := Parse([]byte("old\n"), Options{})
	if err != nil {
		t.Fatal(err)
	}
	destination := *old
	if err := Unmarshal([]byte("a\"b"), &destination, Options{}); err == nil {
		t.Fatal("invalid input was accepted")
	}
	if !destination.EqualFull(old) {
		t.Fatal("failed unmarshal changed the destination")
	}
	if err := Unmarshal([]byte("new\n"), &destination, Options{}); err != nil {
		t.Fatal(err)
	}
	if value, ok := destination.Cell(0, 0); !ok || value != "new" {
		t.Fatalf("successful unmarshal result = %q, %t", value, ok)
	}
	assertErrorCategory(t, Unmarshal([]byte("x"), nil, Options{}), CategoryUnsupportedRepresentation)
}

type failingReader struct{}

func (failingReader) Read([]byte) (int, error) { return 0, errors.New("read failed") }

var _ io.Reader = failingReader{}

type countingReader struct {
	data      []byte
	readBytes int
}

func (r *countingReader) Read(destination []byte) (int, error) {
	if r.readBytes == len(r.data) {
		return 0, io.EOF
	}
	n := copy(destination, r.data[r.readBytes:])
	r.readBytes += n
	return n, nil
}

func assertErrorCategory(t *testing.T, err error, category ErrorCategory) {
	t.Helper()
	structured := asTableError(err)
	if structured == nil || structured.Category() != category {
		t.Fatalf("error = %v, want category %q", err, category)
	}
}

func assertResourceLimit(t *testing.T, err error, limit string) {
	t.Helper()
	assertErrorCategory(t, err, CategoryResourceLimit)
	value, ok := asTableError(err).Limit()
	if !ok || value != limit {
		t.Fatalf("limit = %q, %t, want %q", value, ok, limit)
	}
}

func asTableError(err error) *Error {
	var structured *Error
	if errors.As(err, &structured) {
		return structured
	}
	return nil
}

func checkDiagnostic(t *testing.T, err error, category ErrorCategory, expectedPosition Position, record, field int) {
	t.Helper()
	structured := asTableError(err)
	if structured == nil || structured.Category() != category {
		t.Fatalf("diagnostic = %v, want %q", err, category)
	}
	if position, ok := structured.Position(); !ok || position != expectedPosition {
		t.Fatalf("position = %#v, %t, want %#v", position, ok, expectedPosition)
	}
	if got, ok := structured.Record(); !ok || got != record {
		t.Fatalf("record = %d, %t, want %d", got, ok, record)
	}
	if got, ok := structured.Field(); !ok || got != field {
		t.Fatalf("field = %d, %t, want %d", got, ok, field)
	}
}
