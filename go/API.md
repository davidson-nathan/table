# Go API reference

The implementation is in this module. See the [shared API contract](../docs/table-api.md) and [format specification](../docs/table-format-specification.md).

## Go API surface

The following Go API sketch is **non-runnable**:
It summarizes public names and signatures. See the [Go module](.) for the
implementation and [runnable examples](../docs/examples/README.md) for usage.

```go
package table

import "io"

type Mode uint8

const (
	ModeCsv Mode = iota
	ModeTsv
	ModeAuto
)

type HeaderMode uint8

const (
	HeaderAbsent HeaderMode = iota
	HeaderPresent
)

type RaggedPolicy uint8

const (
	RaggedError RaggedPolicy = iota
	RaggedPadEmpty
	RaggedTruncate
)

type Limits struct {
	MaxInputBytes           int64
	MaxRecords              int64
	MaxDataRows             int64
	MaxFieldsPerRecord      int64
	MaxTotalFields          int64
	MaxColumns              int64
	MaxHeaderBytes          int64
	MaxCellBytes            int64
	MaxTotalCellBytes       int64
	MaxRetainedSourceBytes  int64
	MaxSyntaxMetadataUnits  int64
	MaxDiagnostics          int64
	MaxDiagnosticBytes      int64
	MaxCanonicalOutputBytes int64
}

type Options struct {
	Mode   Mode
	Header HeaderMode
	Ragged RaggedPolicy
	Limits Limits
}

func DefaultOptions() Options
func DefaultLimits() Limits

func Parse(data []byte, opts Options) (*Table, error)
func ParseReader(r io.Reader, opts Options) (*Table, error)
func ParseFile(path string, opts Options) (*Table, error)

func ParseLossless(data []byte, opts Options) (*SourceTree, error)
func ParseReaderLossless(r io.Reader, opts Options) (*SourceTree, error)
func ParseFileLossless(path string, opts Options) (*SourceTree, error)

func Unmarshal(data []byte, dst *Table, opts Options) error
func Marshal(tbl *Table, opts Options) ([]byte, error)

type Table struct{}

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

func (t *Table) Mode() Mode
func (t *Table) HeaderPresent() bool
func (t *Table) ColumnCount() int
func (t *Table) ColumnNames() []string
func (t *Table) ColumnIndex(name string) (int, bool)
func (t *Table) RowCount() int
func (t *Table) RowWidth(row int) (int, bool)
func (t *Table) Row(row int) ([]string, bool)
func (t *Table) Cell(row, column int) (string, bool)
func (t *Table) RaggedPolicy() RaggedPolicy
func (t *Table) RaggedMetadata() RaggedMetadata
func (t *Table) CanonicalBytes(limits Limits) ([]byte, error)
func (t *Table) EqualContent(other *Table) bool
func (t *Table) EqualFormat(other *Table) bool
func (t *Table) EqualPolicy(other *Table) bool
func (t *Table) EqualFull(other *Table) bool

type SourceSpan struct {
	ByteOffset int64
	ByteLength int64
}

type SourceTree struct{}

func (s *SourceTree) Table() *Table
func (s *SourceTree) IdentityBytes() []byte
func (s *SourceTree) HasBOM() bool
func (s *SourceTree) SourceLength() int64
func (s *SourceTree) RecordSpan(record int) (SourceSpan, bool)
func (s *SourceTree) FieldSpan(record, field int) (SourceSpan, bool)
func (s *SourceTree) CellSpan(row, column int) (SourceSpan, bool)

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

type Error struct{}

func (e *Error) Error() string
func (e *Error) Category() ErrorCategory
func (e *Error) Position() (Position, bool)
func (e *Error) Record() (int, bool)
func (e *Error) Field() (int, bool)
func (e *Error) Limit() (string, bool)
func (e *Error) ExpectedWidth() (int, bool)
func (e *Error) ActualWidth() (int, bool)
func (e *Error) FirstOccurrence() (Position, bool)
func (e *Error) Expected() (string, bool)
func (e *Error) Actual() (string, bool)
```

The category constant spellings above are part of the sketch. Their string
values are the stable diagnostic categories. `error` results carrying
structured diagnostics use `*Error`, which is discoverable with standard Go
error unwrapping. `Error()` returns bounded human-readable text and is not a
stable fixture field. The empty `Table` and `SourceTree` declarations stand
for immutable implementation-private state; only values successfully
published by parsing or `Unmarshal` are valid AST/CST values.

