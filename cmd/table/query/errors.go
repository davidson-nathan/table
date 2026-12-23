package query

import "fmt"

const (
	CategoryQuery      = "query"
	CategoryEvaluation = "evaluation"
	CategoryLimit      = "limit"
	CategoryConversion = "conversion"
)

type Error struct {
	category string
	message  string
	position bool
	offset   int64
	line     int64
	column   int64
}

func (e *Error) Error() string {
	if e == nil {
		return ""
	}
	if e.position {
		return fmt.Sprintf("%s: %s at byte %d (line %d, column %d)", e.category, e.message, e.offset, e.line, e.column)
	}
	return e.category + ": " + e.message
}

func (e *Error) Category() string  { return e.category }
func (e *Error) HasPosition() bool { return e.position }
func (e *Error) Offset() int64 {
	if !e.position {
		return -1
	}
	return e.offset
}
func (e *Error) Line() int64 {
	if !e.position {
		return 0
	}
	return e.line
}
func (e *Error) Column() int64 {
	if !e.position {
		return 0
	}
	return e.column
}

func queryError(source []byte, offset int, message string) *Error {
	if offset < 0 {
		offset = 0
	}
	if offset > len(source) {
		offset = len(source)
	}
	line, column := sourcePosition(source, offset)
	return &Error{category: CategoryQuery, message: message, position: true, offset: int64(offset), line: line, column: column}
}

func sourcePosition(source []byte, offset int) (int64, int64) {
	line, column := int64(1), int64(1)
	if offset < 0 {
		offset = 0
	}
	if offset > len(source) {
		offset = len(source)
	}
	for _, b := range source[:offset] {
		if b == '\n' {
			line++
			column = 1
		} else {
			column++
		}
	}
	return line, column
}

func runtimeError(category, message string) *Error {
	return &Error{category: category, message: message}
}

func positionError(err error, source []byte, offset int64) error {
	e, ok := err.(*Error)
	if !ok || e.position {
		return err
	}
	line, column := sourcePosition(source, int(offset))
	return &Error{
		category: e.category,
		message:  e.message,
		position: true,
		offset:   offset,
		line:     line,
		column:   column,
	}
}
