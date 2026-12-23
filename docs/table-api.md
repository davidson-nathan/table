# Table API

**Status:** Complete contract, non-runnable

This document freezes the initial public API and the observable ownership,
lossless, canonical-encoding, mode-selection, limit, equality, and diagnostic
contracts. Plan 020 records the same decisions. Native source remains future
work under plans 031 through 034.

[`docs/table-format-specification.md`](table-format-specification.md) is the sole
format authority for CSV and TSV grammar and format behavior. This API contract
links to that document and does not duplicate its grammar or redefine its
rules.

## AST and CST terminology

The semantic representation is the **AST-level table**, publicly exposed as
`Table`. It contains effective semantic values: a concrete mode, effective
header state, ordered column names, ordered string rows, and ragged recovery
metadata. AST-level values do not retain source spelling.

The concrete syntax tree is **CST**, publicly exposed as `SourceTree`. A CST
owns the original source bytes and the CST-to-source mapping required for
identity and source positions, and exposes one immutable AST-level `Table` view.
`SourceTree` is the owner of source identity. Canonical bytes and CST identity
bytes are different results and are never interchangeable.

The four native implementations remain independent under `c/`, `cpp/`,
`rust/`, and the nested Go module under `go/`. The selected Go public source
layout is flat: `table.go` defines `Table`, `source_tree.go` defines
`SourceTree`, and only `go/internal/cst` is nested. No implementation code is
created by this contract.

## Initial Go API surface

The following is the complete initial Go API sketch. It is **non-runnable**:
it specifies names, signatures, and observable behavior but does not provide
implementations, a module, or executable examples.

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

## Limits and defaults

Every limit field is a signed `int64` so that a negative configured value can
be rejected before any source byte is read. The stable limit key is the exact
lowercase name in the middle column. Each field is normalized independently:
zero selects the published default, a positive finite value is used as
configured, and a negative value is invalid before parsing. Zero never means
unlimited. Every published default below is positive and finite. Arithmetic
and allocations remain checked even for a large positive value.

| Go field | Stable limit key | Published default |
|---|---|---:|
| `MaxInputBytes` | `max_input_bytes` | `16777216` |
| `MaxRecords` | `max_records` | `1000000` |
| `MaxDataRows` | `max_data_rows` | `1000000` |
| `MaxFieldsPerRecord` | `max_fields_per_record` | `16384` |
| `MaxTotalFields` | `max_total_fields` | `16777216` |
| `MaxColumns` | `max_columns` | `16384` |
| `MaxHeaderBytes` | `max_header_bytes` | `1048576` |
| `MaxCellBytes` | `max_cell_bytes` | `1048576` |
| `MaxTotalCellBytes` | `max_total_cell_bytes` | `67108864` |
| `MaxRetainedSourceBytes` | `max_retained_source_bytes` | `16777216` |
| `MaxSyntaxMetadataUnits` | `max_syntax_metadata_units` | `16777216` |
| `MaxDiagnostics` | `max_diagnostics` | `1` |
| `MaxDiagnosticBytes` | `max_diagnostic_bytes` | `65536` |
| `MaxCanonicalOutputBytes` | `max_canonical_output_bytes` | `67108864` |

`DefaultLimits()` returns exactly these values. `DefaultOptions()` returns
`ModeCsv`, `HeaderAbsent`, `RaggedError`, and `DefaultLimits()`. `Options{}`
has the same normalized behavior: CSV, header absent, strict ragged rows, and
these finite defaults. A `Limits{}` value uses the same per-field defaults.
An invalid negative limit is reported before source parsing and publishes no
AST-level table or CST.

The stable key `max_syntax_metadata_units` follows the format specification's
logical accounting rules. Its charge is retained CST metadata, not AST-level
cell data. The stable key is not renamed to `max_cst_metadata_units`.

## Options, entry points, and mode resolution

`Parse` and `ParseReader` produce an immutable AST-level `*Table` only after
complete validation. `ParseFile` has the same result and reads the named file.
The three `ParseLossless` variants produce an immutable CST `*SourceTree` with
its AST view. Reader parsing is a bounded retained parse, not a streaming row
API. Reader and file failures return `io-failure`; no partial result is
published.

`ModeAuto` is rejected by the byte and reader entry points, including `Parse`,
`ParseReader`, `ParseLossless`, `ParseReaderLossless`, and `Unmarshal`, before
parsing because those APIs have no filename. In `ParseFile` and
`ParseFileLossless`, `ModeAuto` resolves only a `.csv` or `.tsv` filename
extension, case-insensitively, before opening the file. An unknown extension is
`invalid-mode`. A concrete mode accepts the caller's path and takes precedence
over its extension. No API performs content sniffing or infers a mode from
delimiters.

`HeaderPresent` and `HeaderAbsent` are explicit selections. An empty source
has effective header state absent even when `HeaderPresent` was selected,
because no header record exists. `RaggedError`, `RaggedPadEmpty`, and
`RaggedTruncate` are explicit policies. The format specification defines their
semantic effects and recovery metadata.

## AST-level `Table` contract

`Table` is the immutable AST-level semantic value. It exposes no mutable
representation fields. Its accessor surface is exactly:

- `Mode()` returns the effective concrete `Mode`, never `ModeAuto`.
- `HeaderPresent()` returns the effective header state.
- `ColumnCount()` returns the effective width. `ColumnNames()` returns the
  ordered header names, or an empty slice for a header-absent table.
- `RowCount()` returns the number of data rows. `RowWidth(row)` returns the
  selected row width and `false` for an invalid row index.
- `Row(row)` returns the ordered string cells and `false` for an invalid row
  index. `Cell(row, column)` returns one string cell and `false` for an
  invalid row or column index.
- `ColumnIndex(name)` performs exact decoded-string lookup, with no trimming,
  case folding, or Unicode normalization. It returns `false` for a missing
  name or for a header-absent table.
- `RaggedPolicy()` returns the effective policy. `RaggedMetadata()` returns
  ordered synthesized-cell and discarded-field events. A synthesized event
  has `Row` and `Column`; a discarded event has `Row`, `Column`, and
  `SourceField`. Their indexes are zero-based and their encounter order is
  retained.
- `CanonicalBytes(limits)` returns all-or-nothing canonical bytes using the
  table's effective concrete mode and normalized `limits`. A nil or unpublished
  receiver returns `unsupported-representation` and a nil byte slice.
- `EqualContent`, `EqualFormat`, `EqualPolicy`, and `EqualFull` implement the
  four equality relations. Content equality compares effective header state,
  ordered column names, row count, row widths, and exact string cells. It
  ignores mode, source spelling, and ragged metadata. Format equality adds
  concrete mode. Policy equality adds the effective ragged policy and both
  ordered recovery-event arrays. Full equality requires both format and
  policy equality. No equality operation compares CST identity bytes.

Rows, columns, and cells are strings. The AST-level table does not infer or
store numeric, Boolean, date, null, formula, or other host types. The exact
validity and canonical spelling rules remain in the linked format
specification.

## CST `SourceTree` contract

`SourceTree` is an immutable CST and the owner of source identity. Its accessor
surface is exactly:

- `Table()` returns the immutable AST-level view for the same accepted source.
- `IdentityBytes()` returns a defensive copy of the original source bytes,
  including any leading BOM, original line endings, final-newline choice,
  quote spelling, multiline spelling, and source fields discarded by
  `RaggedTruncate`.
- `HasBOM()` reports whether the optional leading BOM was present.
- `SourceLength()` reports the exact original source byte length, including a
  retained leading BOM.
- `RecordSpan(record)` returns the original source span for a source record,
  and `FieldSpan(record, field)` returns the original field span, both with
  zero-based source indexes. `CellSpan(row, column)` maps an AST data cell to
  its source field span and returns `false` for a synthesized cell or a cell
  without a source field.

Field spans include the original field spelling and exclude the surrounding
delimiter and structural record ending. A `RecordSpan` starts at the first byte
of the first field after a leading BOM, and includes the structural `LF` or
`CRLF` ending when present. A final record without an ending extends through
the end of source. A `FieldSpan` starts at the first byte of the field spelling
and ends immediately before its delimiter or structural record ending. For a
final field without either, it ends at `SourceLength()`. It includes quote and
doubled-quote bytes. An empty unquoted field has a zero-length span at its field
cursor. An invalid record or field index returns `false`. The BOM is not part
of a record span. Quote spans, doubled-quote spans, line-ending spellings, and
source positions remain required internal CST metadata even when a caller uses
only these byte-span accessors.

The CST must internally retain the source mapping needed by these accessors,
including source record and field spans, quote and doubled-quote spans,
original line-ending spelling, and source positions used by diagnostics. The
Go implementation keeps that representation behind `go/internal/cst`; the
package is an implementation detail and is not a second public API. The
initial contract has no CST editing or mutation operation, so every published
`SourceTree` is unmodified and its identity is available.

AST semantic values and CST identity bytes are intentionally distinct. Parsing
to `Table` does not promise source reproduction. Parsing losslessly to
`SourceTree` does not make canonical bytes equal to identity bytes. Ragged
padding and truncation affect the AST result while the CST retains the source
fields that were accepted and charged.

## Ownership, defensive copies, and concurrency

Successful parse operations publish fully validated immutable values. A failed
operation publishes neither a partial `Table` nor a partial `SourceTree`.
Semantic parsing owns the resulting string and row data. Lossless parsing
copies or otherwise owns all retained source bytes before publishing, so
mutation of the caller's input slice after return cannot change identity
output. The caller must not mutate a byte slice while the parse operation is
still reading it.

`ColumnNames`, `Row`, `RaggedMetadata`, and `IdentityBytes` return defensive
copies. Mutating any returned slice cannot mutate parser-owned state. Strings
are immutable Go values. `Table()` returns an immutable view, and span values
are value results. `Marshal` and `CanonicalBytes` return fresh byte slices and
never retain aliases to caller-owned option or output storage. Options and
limits are values and are normalized before use.

After publication, concurrent read-only calls on one `Table` or `SourceTree`
are supported, as are independent parse operations. No accessor mutates a
published value. Concurrent mutation of caller input during an active parse,
or concurrent mutation of application-owned option storage before a call is
complete, is outside the contract.

## Unmarshal and Marshal

`Unmarshal` is a byte-to-`Table` operation, not a reflection or host-value
decoder. A nil `dst` is `unsupported-representation`. The operation first
parses and validates into a temporary immutable AST-level table. Any failure,
including invalid input, an invalid option, an I/O-independent limit
violation, or a negative configured limit, leaves the destination unchanged as
observable through the public API. On success it replaces `*dst` with the fully validated
immutable value. There is no partially updated destination.

`Marshal` returns canonical bytes and is all-or-nothing. A nil or unpublished
`*Table` is `unsupported-representation`. A valid call uses only `opts.Mode`
and normalized `opts.Limits`, and does not use `opts.Header` or `opts.Ragged`.
`opts.Mode` must be concrete and must
match the table's effective mode. `ModeAuto` and a concrete mode mismatch are
`invalid-mode`; a TSV table therefore requires `Options{Mode: ModeTsv}`. The
operation never converts formats, reflects over host values, evaluates cell
content, or mutates the table. Negative limits are rejected before table
inspection, and `max_canonical_output_bytes` is checked before allocating or
returning output.

The initial contract has no writer-based marshal operation, row iterators,
host reflection encoder, or streaming decoder. Those are not alternate names
for the frozen API and require a later contract. `output-failure` is reserved
for a later writer or output operation; the initial byte-returning operations
report output-budget or semantic failures without emitting a partial result.

## Structured errors and positions

All public operations use the exact category set returned by `ErrorCategory`:

```text
invalid-utf8
invalid-mode
unexpected-token
invalid-quote
unterminated-quoted-field
invalid-control
invalid-record
invalid-header
duplicate-column
invalid-row-width
resource-limit
unsupported-representation
io-failure
output-failure
```

`Category()` returns one of those values. `Position()` returns the complete
source position when one exists: `ByteOffset` is a zero-based byte offset and
`ByteLength` is a nonnegative byte-span length, `Line` is a one-based physical
line, and `Column` is a one-based Unicode-scalar column on that physical line.
`Record()` and
`Field()` return optional zero-based source indexes. The byte offset is
authoritative. A leading BOM is included in source length and position
accounting but is absent from AST cell values.

`Limit()` returns the exact stable lowercase limit key for a resource failure.
`ExpectedWidth()` and `ActualWidth()` expose row-width details when applicable.
`FirstOccurrence()` exposes the complete position of the first header name for
a duplicate-column error. `Expected()` and `Actual()` expose only the bounded
stable token details defined by the format specification. An absent optional
detail returns `false`. Diagnostic text is bounded and is not a stable API
field; it never contains complete source input, environment values, or
secrets.

Source errors carry the required position group and stable indexes defined by
the format specification. API errors without a source position omit that
group. Limit validation and mode/representation validation happen before
source parsing, and no failed operation publishes a partial value.

## Input trust and ownership across languages

Treat all source bytes as untrusted. Cells remain strings and are never
evaluated or used to select files, modes, or external resources. Only an
explicit file API opens a caller-supplied path. Automatic mode selection uses
the filename extension, without inspecting source content. The format
specification defines validation, limits, and diagnostic precedence.

A failed parse publishes no table or source tree. Failed unmarshalling leaves
the destination unchanged, and byte-returning canonical encoders return no
partial output. Do not mutate input while a parse is reading it. Lossless
parsing retains its own source bytes, so changes to the original input after
return cannot alter identity output.

| Language | Ownership and lifetime |
|---|---|
| C | Initialize and destroy tables and source trees with their matching functions. Cell and column strings are borrowed from the table. A tree's table view is borrowed from the tree. Release an owned identity copy with `table_bytes_destroy`. |
| C++ | Tables and trees own their storage. A tree's table pointer remains valid while the tree is alive and unmoved. Identity bytes are returned as an owned string. |
| Rust | Table accessors and identity slices borrow from their owners. Copy an identity slice if it must outlive the tree. |
| Go | Accessors return defensive copies where needed, including identity bytes and the table view. Concurrent read-only access and independent parses are supported. |

Canonical encoding and identity rendering are separate operations. Identity
preserves source bytes, including fields discarded by ragged-row recovery.
The C, C++, and Rust APIs do not declare a broader concurrency guarantee.

## Native equivalence and scope

The C, C++, Rust, and Go implementations independently own their lexers,
parsers, AST-level tables, CST/`SourceTree` values, encoders, diagnostics,
limits, tests, specification runners, and fuzz harnesses. They do not import,
include, link to, wrap, or generate another implementation's parser or
AST/CST storage. Equivalent observable behavior is measured against the
normative format specification and shared fixtures, not against a shared
object layout.

This contract defines no native source, manifest, test, fixture, directory
skeleton, Makefile target, dependency, runnable example, writer API, iterator,
reflection encoder, or streaming API.

## Versioned C ABI

The binding boundary is the public header `c/include/table_abi.h` and the
shared `table_abi` library. It wraps the frozen native C API; it does not
expose native structure layouts. ABI version 1.0 is represented by major and
minor macros and by `table_abi_version()`, whose high 16 bits are the major
version and low 16 bits are the minor version. A consumer requires an equal
major and a provider minor version at least as high as its requirement.
`table_abi_features()` reports capability bits. Consumers test the relevant
`TABLE_ABI_FEATURE_*` bits and ignore unknown bits.

ABI enum values preserve the native numeric values. Input enums outside their
defined sets return `TABLE_ABI_STATUS_INVALID_ARGUMENT`; output enum values
unknown to a consumer remain tolerable. Category names return an empty string
for an unknown category, while mode and ragged names return null.

The options, limits, error, bytes, position, and source-span value structures
begin with `struct_size`. Callers set this to the size of the structure they
provide. Providers reject structures too small for the supported version and
do not access fields before validating their size. Fields are append-only;
removal or reordering requires a major-version change.

Table and source-tree handles are opaque and have one owner. Destroy functions
take a pointer to the handle, release it, and set it to null, making repeated
destruction safe. Borrowed table views must not be destroyed or used as
unmarshal destinations. Returned bytes are caller-owned and released with
`table_abi_bytes_destroy`, which clears the value. Errors own no memory; their
string members are borrowed and remain valid until the next call using that
error value. Accessor strings and spans are borrowed from their owning handle
until it is destroyed. The table view borrowed from a source tree is valid only
while the source tree remains alive. Read-only concurrent access follows the
native contract; concurrent mutation is unsupported.

The first ABI excludes reader callbacks and `TableReader` entry points,
equality helpers, and native initialization functions. Parsing and encoding
behavior is provided by the native public API; no parser logic or native
structure layout is part of the ABI boundary.

Last reviewed: 2026-09-04
