package output

import (
	"bytes"
	"encoding/csv"
	"errors"
	"fmt"
	"strings"

	"github.com/davidson-nathan/table/go"
	"table-cli/cmd/table/adapter"
	"table-cli/cmd/table/config"
	"table-cli/cmd/table/query"
)

// TableOptions controls native CSV or TSV output.
type TableOptions struct {
	Target       table.Mode
	OutputHeader string
	Columns      []string
	Ragged       string
	Source       adapter.Metadata
}

// EncodeTable converts exactly one table-shaped query result into canonical
// CSV or TSV through the public table API.
func EncodeTable(result any, opts TableOptions) ([]byte, *config.Error) {
	limits := table.DefaultLimits()
	if err := checkDuplicateColumns(opts.Columns); err != nil {
		return nil, err
	}

	data, objectRows, knownKind, sourceHeader, sourceColumns, hasSource, err := shapeOf(result, opts)
	if err != nil {
		return nil, err
	}

	columns := sourceColumns
	if len(opts.Columns) > 0 {
		columns = opts.Columns
	}

	header := sourceHeader
	switch opts.OutputHeader {
	case "present":
		header = true
	case "absent":
		header = false
	default:
		// Auto preserves a source or envelope header only for object rows.
		// Row arrays are headerless by shape, and an empty result keeps the
		// source header so the schema is not lost.
		header = hasSource && sourceHeader && (objectRows || !knownKind)
	}

	var rows [][]string
	if objectRows || !knownKind && header && len(columns) > 0 {
		rows, err = objectTable(data, columns, len(opts.Columns) == 0)
	} else {
		rows, err = arrayTable(data, columns, header, opts.Ragged, limits)
	}
	if err != nil {
		return nil, err
	}

	if header {
		if len(columns) == 0 {
			return nil, config.FailCategory("column", config.ExitConversion, "output header requires column names; use --column or header-present input")
		}
		if err := checkDuplicateColumns(columns); err != nil {
			return nil, err
		}
		for _, name := range columns {
			if name == "" {
				return nil, config.FailCategory("column", config.ExitConversion, "output column names must not be empty")
			}
		}
	}

	if err := checkLimits(columns, rows, header, limits); err != nil {
		return nil, err
	}

	records := make([][]string, 0, len(rows)+1)
	if header {
		records = append(records, columns)
	}
	records = append(records, rows...)

	intermediate, err := writeIntermediate(records, opts.Target, limits)
	if err != nil {
		return nil, err
	}

	headerMode := table.HeaderAbsent
	if header {
		headerMode = table.HeaderPresent
	}
	parseLimits := limits
	parseLimits.MaxInputBytes = limits.MaxCanonicalOutputBytes
	parsed, parseErr := table.Parse(intermediate, table.Options{
		Mode:   opts.Target,
		Header: headerMode,
		Ragged: table.RaggedError,
		Limits: parseLimits,
	})
	if parseErr != nil {
		return nil, config.Fail(config.ExitOutput, "cannot represent table output: %s", describeTableError(parseErr))
	}
	encoded, marshalErr := table.Marshal(parsed, table.Options{
		Mode:   opts.Target,
		Header: headerMode,
		Ragged: table.RaggedError,
		Limits: limits,
	})
	if marshalErr != nil {
		return nil, config.Fail(config.ExitOutput, "cannot encode table output: %s", describeTableError(marshalErr))
	}
	if int64(len(encoded)) > limits.MaxCanonicalOutputBytes {
		return nil, config.Fail(config.ExitOutput, "table output exceeds %d bytes", limits.MaxCanonicalOutputBytes)
	}
	return encoded, nil
}

// shapeOf classifies the single result and returns its rows plus the table
// metadata available for output.
func shapeOf(result any, opts TableOptions) (data []any, objectRows, knownKind, sourceHeader bool, sourceColumns []string, hasSource bool, err *config.Error) {
	switch value := result.(type) {
	case *query.Object:
		envelope, envelopeErr := readEnvelope(value, opts.Columns)
		if envelopeErr != nil {
			return nil, false, false, false, nil, false, envelopeErr
		}
		return envelope.rows, envelope.header, true, envelope.header, envelope.columns, true, nil
	case []any:
		data = value
		if len(data) > 0 {
			knownKind = true
			switch data[0].(type) {
			case *query.Object:
				objectRows = true
			case []any:
				objectRows = false
			default:
				return nil, false, false, false, nil, false, config.Fail(config.ExitConversion, "native table rows must be arrays or objects")
			}
			for _, row := range data {
				switch row.(type) {
				case *query.Object:
					if !objectRows {
						return nil, false, false, false, nil, false, config.Fail(config.ExitConversion, "native table rows mix arrays and objects")
					}
				case []any:
					if objectRows {
						return nil, false, false, false, nil, false, config.Fail(config.ExitConversion, "native table rows mix arrays and objects")
					}
				default:
					return nil, false, false, false, nil, false, config.Fail(config.ExitConversion, "native table rows must be arrays or objects")
				}
			}
		}
		return data, objectRows, knownKind, opts.Source.Header, opts.Source.Columns, opts.Source.HasSource, nil
	default:
		return nil, false, false, false, nil, false, config.Fail(config.ExitConversion, "native output requires exactly one array or table envelope result")
	}
}

type envelope struct {
	header  bool
	columns []string
	rows    []any
}

func readEnvelope(object *query.Object, explicit []string) (*envelope, *config.Error) {
	headerValue, ok := object.Get("header")
	if !ok {
		return nil, config.Fail(config.ExitConversion, "table envelope requires a header field")
	}
	header, ok := headerValue.(bool)
	if !ok {
		return nil, config.Fail(config.ExitConversion, "table envelope header must be a boolean")
	}

	columnsValue, ok := object.Get("columns")
	if !ok {
		return nil, config.Fail(config.ExitConversion, "table envelope requires a columns field")
	}
	columnValues, ok := columnsValue.([]any)
	if !ok {
		return nil, config.FailCategory("column", config.ExitConversion, "table envelope columns must be an array")
	}
	columns := make([]string, len(columnValues))
	for index, value := range columnValues {
		name, ok := value.(string)
		if !ok {
			return nil, config.FailCategory("column", config.ExitConversion, "table envelope columns must be strings")
		}
		columns[index] = name
	}

	rowsValue, ok := object.Get("rows")
	if !ok {
		return nil, config.Fail(config.ExitConversion, "table envelope requires a rows field")
	}
	rows, ok := rowsValue.([]any)
	if !ok {
		return nil, config.Fail(config.ExitConversion, "table envelope rows must be an array")
	}

	if header {
		if len(columns) == 0 {
			return nil, config.FailCategory("column", config.ExitConversion, "table envelope with a header requires columns")
		}
		if err := checkDuplicateColumns(columns); err != nil {
			return nil, err
		}
		for _, row := range rows {
			if _, ok := row.(*query.Object); !ok {
				return nil, config.Fail(config.ExitConversion, "table envelope with a header requires object rows")
			}
		}
	} else {
		if len(columns) > 0 && len(explicit) == 0 {
			return nil, config.FailCategory("column", config.ExitConversion, "table envelope without a header must not carry columns unless --column replaces them")
		}
		for _, row := range rows {
			if _, ok := row.([]any); !ok {
				return nil, config.Fail(config.ExitConversion, "table envelope without a header requires array rows")
			}
		}
	}
	return &envelope{header: header, columns: columns, rows: rows}, nil
}

func objectTable(data []any, columns []string, strict bool) ([][]string, *config.Error) {
	if len(columns) == 0 {
		return nil, config.FailCategory("column", config.ExitConversion, "object rows require --column names or header-present source metadata")
	}
	rows := make([][]string, 0, len(data))
	for _, value := range data {
		object, ok := value.(*query.Object)
		if !ok {
			return nil, config.Fail(config.ExitConversion, "native table rows must be arrays or objects")
		}
		if strict {
			if err := checkObjectFields(object, columns); err != nil {
				return nil, err
			}
		}
		row := make([]string, len(columns))
		for index, name := range columns {
			field, ok := object.Get(name)
			if !ok {
				return nil, config.FailCategory("column", config.ExitConversion, "row is missing output column %q", clip(name))
			}
			text, ok := field.(string)
			if !ok {
				return nil, config.Fail(config.ExitConversion, "output column %q is not a string cell", clip(name))
			}
			row[index] = text
		}
		rows = append(rows, row)
	}
	return rows, nil
}

func arrayTable(data []any, columns []string, header bool, ragged string, limits table.Limits) ([][]string, *config.Error) {
	expected := -1
	if header && len(columns) > 0 {
		expected = len(columns)
	}
	if expected < 0 && len(data) > 0 {
		first, ok := data[0].([]any)
		if !ok {
			return nil, config.Fail(config.ExitConversion, "native table rows must be arrays or objects")
		}
		expected = len(first)
	}
	if expected < 0 {
		expected = 0
	}
	if int64(expected) > limits.MaxColumns {
		return nil, config.Fail(config.ExitOutput, "table output exceeds %d columns", limits.MaxColumns)
	}

	rows := make([][]string, 0, len(data))
	for rowIndex, value := range data {
		cells, ok := value.([]any)
		if !ok {
			return nil, config.Fail(config.ExitConversion, "native table rows must be arrays or objects")
		}
		width := len(cells)
		if width != expected {
			switch ragged {
			case "pad":
				if width > expected {
					return nil, widthError(rowIndex, expected, width)
				}
			case "truncate":
				if width < expected {
					return nil, widthError(rowIndex, expected, width)
				}
			default:
				return nil, widthError(rowIndex, expected, width)
			}
		}
		copyWidth := width
		if ragged == "truncate" && width > expected {
			copyWidth = expected
		}
		row := make([]string, 0, expected)
		for cellIndex := 0; cellIndex < copyWidth; cellIndex++ {
			text, ok := cells[cellIndex].(string)
			if !ok {
				return nil, config.Fail(config.ExitConversion, "row %d cell %d is not a string", rowIndex, cellIndex)
			}
			row = append(row, text)
		}
		if ragged == "pad" && width < expected {
			for cellIndex := width; cellIndex < expected; cellIndex++ {
				row = append(row, "")
			}
		}
		rows = append(rows, row)
	}

	if expected == 0 && len(rows) > 0 {
		return nil, config.Fail(config.ExitConversion, "native table rows must contain at least one cell")
	}
	if header && len(columns) != expected {
		return nil, config.FailCategory("column", config.ExitConversion, "output header has %d column names for %d columns", len(columns), expected)
	}
	return rows, nil
}

// limitWriter accumulates output and refuses to grow past a byte limit, so a
// large intermediate is rejected while it is being written.
type limitWriter struct {
	buffer bytes.Buffer
	limit  int64
}

var errOutputLimit = errors.New("output limit exceeded")

func (w *limitWriter) Write(p []byte) (int, error) {
	if int64(len(p)) > w.limit-int64(w.buffer.Len()) {
		return 0, errOutputLimit
	}
	return w.buffer.Write(p)
}

func (w *limitWriter) WriteByte(c byte) error {
	if int64(w.buffer.Len())+1 > w.limit {
		return errOutputLimit
	}
	return w.buffer.WriteByte(c)
}

func (w *limitWriter) WriteString(s string) error {
	if int64(len(s)) > w.limit-int64(w.buffer.Len()) {
		return errOutputLimit
	}
	_, err := w.buffer.WriteString(s)
	return err
}

func (w *limitWriter) Bytes() []byte { return w.buffer.Bytes() }

func writeIntermediate(records [][]string, mode table.Mode, limits table.Limits) ([]byte, *config.Error) {
	sink := &limitWriter{limit: limits.MaxCanonicalOutputBytes}
	delimiter := byte(',')
	if mode == table.ModeTsv {
		delimiter = '\t'
	}
	writer := csv.NewWriter(sink)
	writer.Comma = rune(delimiter)
	first := true
	for _, record := range records {
		// A leading byte-order mark in the first cell would be consumed by the
		// parser as an input BOM, silently dropping cell text. Quote the first
		// record so the mark stays part of the field value.
		if first && len(record) > 0 && strings.HasPrefix(record[0], "\ufeff") {
			writer.Flush()
			if err := writeQuotedRecord(sink, record, delimiter); err != nil {
				return nil, intermediateError(err, limits)
			}
			first = false
			continue
		}
		first = false
		// encoding/csv writes a lone empty field as an empty line, which the
		// table parser rejects as an empty record. Quote it explicitly.
		if len(record) == 1 && record[0] == "" {
			writer.Flush()
			if err := sink.WriteString("\"\"\n"); err != nil {
				return nil, intermediateError(err, limits)
			}
			continue
		}
		if err := writer.Write(record); err != nil {
			return nil, intermediateError(err, limits)
		}
	}
	writer.Flush()
	if err := writer.Error(); err != nil {
		return nil, intermediateError(err, limits)
	}
	return sink.Bytes(), nil
}

func intermediateError(err error, limits table.Limits) *config.Error {
	if errors.Is(err, errOutputLimit) {
		return config.Fail(config.ExitOutput, "table output exceeds %d bytes", limits.MaxCanonicalOutputBytes)
	}
	return config.Fail(config.ExitOutput, "cannot encode table output: %s", err)
}

// writeQuotedRecord writes one record with every field quoted. The table
// parser accepts quoted fields in both modes, and quoting keeps ambiguous
// leading text such as a byte-order mark from being reinterpreted.
func writeQuotedRecord(writer *limitWriter, record []string, delimiter byte) error {
	for index, field := range record {
		if index > 0 {
			if err := writer.WriteByte(delimiter); err != nil {
				return err
			}
		}
		if err := writer.WriteByte('"'); err != nil {
			return err
		}
		for i := 0; i < len(field); i++ {
			if field[i] == '"' {
				if err := writer.WriteByte('"'); err != nil {
					return err
				}
			}
			if err := writer.WriteByte(field[i]); err != nil {
				return err
			}
		}
		if err := writer.WriteByte('"'); err != nil {
			return err
		}
	}
	return writer.WriteByte('\n')
}

func checkDuplicateColumns(columns []string) *config.Error {
	seen := make(map[string]struct{}, len(columns))
	for _, name := range columns {
		if _, exists := seen[name]; exists {
			return config.FailCategory("column", config.ExitConversion, "duplicate output column %q", clip(name))
		}
		seen[name] = struct{}{}
	}
	return nil
}

func checkObjectFields(object *query.Object, columns []string) *config.Error {
	allowed := make(map[string]struct{}, len(columns))
	for _, name := range columns {
		allowed[name] = struct{}{}
	}
	for _, key := range object.Keys() {
		if _, ok := allowed[key]; !ok {
			return config.FailCategory("column", config.ExitConversion, "object field %q is not an output column; use --column", clip(key))
		}
	}
	return nil
}

func checkLimits(columns []string, rows [][]string, header bool, limits table.Limits) *config.Error {
	if int64(len(rows)) > limits.MaxDataRows {
		return config.Fail(config.ExitOutput, "table output exceeds %d rows", limits.MaxDataRows)
	}
	width := 0
	if len(rows) > 0 {
		width = len(rows[0])
	}
	if header && len(columns) > width {
		width = len(columns)
	}
	if int64(width) > limits.MaxColumns {
		return config.Fail(config.ExitOutput, "table output exceeds %d columns", limits.MaxColumns)
	}
	total := int64(0)
	charge := func(value string) bool {
		if int64(len(value)) > limits.MaxTotalCellBytes-total {
			return false
		}
		total += int64(len(value))
		return true
	}
	if header {
		for _, name := range columns {
			if !charge(name) {
				return config.Fail(config.ExitOutput, "table output exceeds %d cell bytes", limits.MaxTotalCellBytes)
			}
		}
	}
	for _, row := range rows {
		for _, cell := range row {
			if !charge(cell) {
				return config.Fail(config.ExitOutput, "table output exceeds %d cell bytes", limits.MaxTotalCellBytes)
			}
		}
	}
	return nil
}

// clip bounds a diagnostic value so stderr stays concise for hostile input.
func clip(value string) string {
	const largest = 64
	if len(value) <= largest {
		return value
	}
	return value[:largest] + "..."
}

func widthError(row, expected, actual int) *config.Error {
	return config.Fail(config.ExitConversion, "row %d has width %d, expected %d", row, actual, expected)
}

func describeTableError(err error) string {
	var structured *table.Error
	if errors.As(err, &structured) {
		message := string(structured.Category())
		if limit, ok := structured.Limit(); ok {
			message += " (" + limit + ")"
		}
		if position, ok := structured.Position(); ok {
			message += fmt.Sprintf(" at line %d, column %d", position.Line, position.Column)
		}
		return message
	}
	return strings.TrimPrefix(err.Error(), "table: ")
}
