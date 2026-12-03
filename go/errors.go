package table

import "strconv"

type ErrorCategory string

const (
	CategoryInvalidUTF8               ErrorCategory = "invalid-utf8"
	CategoryInvalidMode               ErrorCategory = "invalid-mode"
	CategoryUnexpectedToken           ErrorCategory = "unexpected-token"
	CategoryInvalidQuote              ErrorCategory = "invalid-quote"
	CategoryUnterminatedQuotedField   ErrorCategory = "unterminated-quoted-field"
	CategoryInvalidControl            ErrorCategory = "invalid-control"
	CategoryInvalidRecord             ErrorCategory = "invalid-record"
	CategoryInvalidHeader             ErrorCategory = "invalid-header"
	CategoryDuplicateColumn           ErrorCategory = "duplicate-column"
	CategoryInvalidRowWidth           ErrorCategory = "invalid-row-width"
	CategoryResourceLimit             ErrorCategory = "resource-limit"
	CategoryUnsupportedRepresentation ErrorCategory = "unsupported-representation"
	CategoryIOFailure                 ErrorCategory = "io-failure"
	CategoryOutputFailure             ErrorCategory = "output-failure"
)

type Position struct {
	ByteOffset int64
	ByteLength int64
	Line       int64
	Column     int64
}

type Error struct {
	category      ErrorCategory
	position      Position
	hasPosition   bool
	record        int
	hasRecord     bool
	field         int
	hasField      bool
	limit         string
	hasLimit      bool
	expectedWidth int
	actualWidth   int
	hasWidths     bool
	first         Position
	hasFirst      bool
	expected      string
	hasExpected   bool
	actual        string
	hasActual     bool
}

func newError(category ErrorCategory) *Error {
	return &Error{category: category}
}

func positionedError(category ErrorCategory, p Position, record, field int) *Error {
	e := &Error{category: category, position: p, hasPosition: true}
	if record >= 0 {
		e.record, e.hasRecord = record, true
	}
	if field >= 0 {
		e.field, e.hasField = field, true
	}
	return e
}

func resourceError(limit string) *Error {
	return &Error{category: CategoryResourceLimit, limit: limit, hasLimit: true}
}

func (e *Error) Error() string {
	if e == nil {
		return "table: unknown error"
	}
	if e.hasLimit {
		return "table: " + string(e.category) + " (" + e.limit + ")"
	}
	return "table: " + string(e.category)
}

func (e *Error) Category() ErrorCategory {
	if e == nil {
		return ""
	}
	return e.category
}

func (e *Error) Position() (Position, bool) {
	if e == nil {
		return Position{}, false
	}
	return e.position, e.hasPosition
}

func (e *Error) Record() (int, bool) {
	if e == nil {
		return 0, false
	}
	return e.record, e.hasRecord
}

func (e *Error) Field() (int, bool) {
	if e == nil {
		return 0, false
	}
	return e.field, e.hasField
}

func (e *Error) Limit() (string, bool) {
	if e == nil {
		return "", false
	}
	return e.limit, e.hasLimit
}

func (e *Error) ExpectedWidth() (int, bool) {
	if e == nil {
		return 0, false
	}
	return e.expectedWidth, e.hasWidths
}

func (e *Error) ActualWidth() (int, bool) {
	if e == nil {
		return 0, false
	}
	return e.actualWidth, e.hasWidths
}

func (e *Error) FirstOccurrence() (Position, bool) {
	if e == nil {
		return Position{}, false
	}
	return e.first, e.hasFirst
}

func (e *Error) Expected() (string, bool) {
	if e == nil {
		return "", false
	}
	return e.expected, e.hasExpected
}

func (e *Error) Actual() (string, bool) {
	if e == nil {
		return "", false
	}
	return e.actual, e.hasActual
}

func (e *Error) withWidths(expected, actual int) *Error {
	e.expectedWidth, e.actualWidth, e.hasWidths = expected, actual, true
	return e
}

func (e *Error) withFirst(position Position) *Error {
	e.first, e.hasFirst = position, true
	return e
}

func diagnosticSize(e *Error) int64 {
	if e == nil {
		return 0
	}
	size := int64(len("category=")) + int64(len(e.category)) + 1
	add := func(s string) {
		if int64(len(s)) > int64(^uint64(0)>>1)-size {
			size = int64(^uint64(0) >> 1)
			return
		}
		size += int64(len(s))
	}
	addField := func(key string, value string) {
		add(key)
		add("=")
		add(value)
		add("\n")
	}
	addInt := func(key string, value int64) { addField(key, strconv.FormatInt(value, 10)) }
	if e.hasPosition {
		addInt("byte_offset", e.position.ByteOffset)
		addInt("byte_length", e.position.ByteLength)
		addInt("line", e.position.Line)
		addInt("column", e.position.Column)
	}
	if e.hasRecord {
		addInt("record", int64(e.record))
	}
	if e.hasField {
		addInt("field", int64(e.field))
	}
	if e.hasLimit {
		addField("limit", e.limit)
	}
	if e.hasWidths {
		addInt("expected_width", int64(e.expectedWidth))
		addInt("actual_width", int64(e.actualWidth))
	}
	if e.hasFirst {
		addInt("first_byte_offset", e.first.ByteOffset)
		addInt("first_byte_length", e.first.ByteLength)
		addInt("first_line", e.first.Line)
		addInt("first_column", e.first.Column)
	}
	if e.hasExpected {
		addField("expected", e.expected)
	}
	if e.hasActual {
		addField("actual", e.actual)
	}
	return size
}

func enforceDiagnosticBudget(err *Error, limits Limits) *Error {
	if err == nil || err.category == CategoryResourceLimit && (err.limit == "max_diagnostics" || err.limit == "max_diagnostic_bytes") {
		return err
	}
	if limits.MaxDiagnostics < 1 {
		return resourceError("max_diagnostics")
	}
	if diagnosticSize(err) > limits.MaxDiagnosticBytes {
		return resourceError("max_diagnostic_bytes")
	}
	return err
}

func ioError() *Error { return newError(CategoryIOFailure) }
