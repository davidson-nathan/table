package table

import "github.com/davidson-nathan/table/go/internal/cst"

type SynthesizedCell struct {
	Row    int
	Column int
}

type DiscardedField struct {
	Row         int
	Column      int
	SourceField int
}

type RaggedMetadata struct {
	Synthesized []SynthesizedCell
	Discarded   []DiscardedField
}

type Table struct {
	published   bool
	mode        Mode
	header      bool
	columnCount int
	columns     []string
	rows        [][]string
	ragged      RaggedPolicy
	metadata    RaggedMetadata
	columnIndex map[string]int
}

func (t *Table) Mode() Mode {
	if t == nil || !t.published {
		return ModeCsv
	}
	return t.mode
}

func (t *Table) HeaderPresent() bool { return t != nil && t.published && t.header }

func (t *Table) ColumnCount() int {
	if t == nil || !t.published {
		return 0
	}
	return t.columnCount
}

func (t *Table) ColumnNames() []string {
	if t == nil || !t.published {
		return []string{}
	}
	return append([]string{}, t.columns...)
}

func (t *Table) ColumnIndex(name string) (int, bool) {
	if t == nil || !t.published || !t.header {
		return 0, false
	}
	index, ok := t.columnIndex[name]
	return index, ok
}

func (t *Table) RowCount() int {
	if t == nil || !t.published {
		return 0
	}
	return len(t.rows)
}

func (t *Table) RowWidth(row int) (int, bool) {
	if t == nil || !t.published || row < 0 || row >= len(t.rows) {
		return 0, false
	}
	return len(t.rows[row]), true
}

func (t *Table) Row(row int) ([]string, bool) {
	if t == nil || !t.published || row < 0 || row >= len(t.rows) {
		return nil, false
	}
	return append([]string{}, t.rows[row]...), true
}

func (t *Table) Cell(row, column int) (string, bool) {
	if t == nil || !t.published || row < 0 || row >= len(t.rows) || column < 0 || column >= len(t.rows[row]) {
		return "", false
	}
	return t.rows[row][column], true
}

func (t *Table) RaggedPolicy() RaggedPolicy {
	if t == nil || !t.published {
		return RaggedError
	}
	return t.ragged
}

func (t *Table) RaggedMetadata() RaggedMetadata {
	if t == nil || !t.published {
		return RaggedMetadata{Synthesized: []SynthesizedCell{}, Discarded: []DiscardedField{}}
	}
	return RaggedMetadata{
		Synthesized: append([]SynthesizedCell{}, t.metadata.Synthesized...),
		Discarded:   append([]DiscardedField{}, t.metadata.Discarded...),
	}
}

func (t *Table) EqualContent(other *Table) bool {
	if !t.valid() || !other.valid() || t.header != other.header || len(t.columns) != len(other.columns) || len(t.rows) != len(other.rows) {
		return false
	}
	for i := range t.columns {
		if t.columns[i] != other.columns[i] {
			return false
		}
	}
	for row := range t.rows {
		if len(t.rows[row]) != len(other.rows[row]) {
			return false
		}
		for column := range t.rows[row] {
			if t.rows[row][column] != other.rows[row][column] {
				return false
			}
		}
	}
	return true
}

func (t *Table) EqualFormat(other *Table) bool {
	return t.EqualContent(other) && t.mode == other.mode
}

func (t *Table) EqualPolicy(other *Table) bool {
	if !t.EqualContent(other) || t.ragged != other.ragged || len(t.metadata.Synthesized) != len(other.metadata.Synthesized) || len(t.metadata.Discarded) != len(other.metadata.Discarded) {
		return false
	}
	for i, event := range t.metadata.Synthesized {
		if event != other.metadata.Synthesized[i] {
			return false
		}
	}
	for i, event := range t.metadata.Discarded {
		if event != other.metadata.Discarded[i] {
			return false
		}
	}
	return true
}

func (t *Table) EqualFull(other *Table) bool {
	return t.EqualFormat(other) && t.EqualPolicy(other)
}

func (t *Table) valid() bool { return t != nil && t.published }

func (t *Table) clone() *Table {
	if !t.valid() {
		return nil
	}
	copyValue := &Table{
		published:   true,
		mode:        t.mode,
		header:      t.header,
		columnCount: t.columnCount,
		columns:     append([]string{}, t.columns...),
		rows:        make([][]string, len(t.rows)),
		ragged:      t.ragged,
		metadata: RaggedMetadata{
			Synthesized: append([]SynthesizedCell{}, t.metadata.Synthesized...),
			Discarded:   append([]DiscardedField{}, t.metadata.Discarded...),
		},
		columnIndex: make(map[string]int, len(t.columnIndex)),
	}
	for row := range t.rows {
		copyValue.rows[row] = append([]string{}, t.rows[row]...)
	}
	for name, index := range t.columnIndex {
		copyValue.columnIndex[name] = index
	}
	return copyValue
}

type tableBuilder struct {
	table         *Table
	options       Options
	rows          [][]string
	sourceRecords int
}

type fieldRef struct {
	record int
	field  int
}

func newTableBuilder(options Options) *tableBuilder {
	return &tableBuilder{
		table:   &Table{mode: options.Mode, ragged: options.Ragged, columns: []string{}, rows: [][]string{}, metadata: RaggedMetadata{Synthesized: []SynthesizedCell{}, Discarded: []DiscardedField{}}, columnIndex: map[string]int{}},
		options: options,
	}
}

func (b *tableBuilder) applyRecord(record cst.Record, sourceRecord int) *Error {
	if b.options.Header == HeaderPresent && sourceRecord == 0 {
		if int64(len(record.Fields)) > b.options.Limits.MaxColumns {
			return resourceError("max_columns")
		}
		columns := make([]string, len(record.Fields))
		index := make(map[string]int, len(record.Fields))
		for fieldIndex, field := range record.Fields {
			if field.Value == "" {
				return positionedError(CategoryInvalidHeader, positionFromCST(field.Start, field.Span.Length), 0, fieldIndex)
			}
			if firstIndex, exists := index[field.Value]; exists {
				first := record.Fields[firstIndex]
				errorValue := positionedError(CategoryDuplicateColumn, positionFromCST(field.Start, field.Span.Length), 0, fieldIndex)
				return errorValue.withFirst(positionFromCST(first.Start, first.Span.Length))
			}
			columns[fieldIndex] = field.Value
			index[field.Value] = fieldIndex
		}
		b.table.header = true
		b.table.columns = columns
		b.table.columnCount = len(columns)
		b.table.columnIndex = index
		return nil
	}

	if int64(len(b.rows)) >= b.options.Limits.MaxDataRows {
		return resourceError("max_data_rows")
	}
	width := len(record.Fields)
	if b.table.columnCount == 0 && len(b.rows) == 0 {
		if int64(width) > b.options.Limits.MaxColumns {
			return resourceError("max_columns")
		}
		b.table.columnCount = width
	}
	expected := b.table.columnCount
	if len(b.rows) > 0 || b.table.header || expected > 0 {
		if width != expected {
			if b.options.Ragged == RaggedError || b.options.Ragged == RaggedPadEmpty && width > expected || b.options.Ragged == RaggedTruncate && width < expected {
				position := Position{ByteOffset: record.Span.Offset, ByteLength: record.DataLength, Line: 1, Column: 1}
				if len(record.Fields) > 0 {
					position = positionFromCST(record.Fields[0].Start, record.DataLength)
				}
				position.ByteLength = record.DataLength
				errorValue := positionedError(CategoryInvalidRowWidth, position, sourceRecord, -1).withWidths(expected, width)
				if width > expected {
					errorValue.field, errorValue.hasField = expected, true
				}
				return errorValue
			}
		}
	}

	row := make([]string, 0, expected)
	copyWidth := width
	if b.options.Ragged == RaggedTruncate && width > expected {
		copyWidth = expected
	}
	for fieldIndex := 0; fieldIndex < copyWidth; fieldIndex++ {
		row = append(row, record.Fields[fieldIndex].Value)
	}
	if b.options.Ragged == RaggedPadEmpty && width < expected {
		for column := width; column < expected; column++ {
			row = append(row, "")
			b.table.metadata.Synthesized = append(b.table.metadata.Synthesized, SynthesizedCell{Row: len(b.rows), Column: column})
		}
	}
	if b.options.Ragged == RaggedTruncate && width > expected {
		for fieldIndex := expected; fieldIndex < width; fieldIndex++ {
			b.table.metadata.Discarded = append(b.table.metadata.Discarded, DiscardedField{Row: len(b.rows), Column: fieldIndex, SourceField: fieldIndex})
		}
	}
	b.rows = append(b.rows, row)
	b.table.rows = b.rows
	return nil
}

func (b *tableBuilder) finish() *Table {
	b.table.published = true
	return b.table
}

func positionFromCST(position cst.Position, length int64) Position {
	return Position{ByteOffset: position.Offset, ByteLength: length, Line: position.Line, Column: position.Column}
}
