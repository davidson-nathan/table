# Table Format Specification

**Status:** Normative

This document is the single normative authority for the initial `table` CSV and
TSV formats and for their shared specification-fixture companions. It freezes
the format behavior described by plan 010 and the observable AST-level `Table`
and CST/`SourceTree` boundaries described by plan 020. The plans, API documentation,
security documentation, release documentation, and native implementations must
not redefine a rule in this document.

The immutable specification versions are:

| Mode | Version | Extension | Delimiter | Quote |
|---|---|---|---|---|
| CSV | `table-csv-1.0` | `.csv` | ASCII comma, `U+002C`, byte `2C` | ASCII double quote, `U+0022`, byte `22` |
| TSV | `table-tsv-1.0` | `.tsv` | horizontal tab, `U+0009`, byte `09` | ASCII double quote, `U+0022`, byte `22` |

An incompatible change requires a new mode specification version. A new
delimiter, extension, or dialect cannot silently change either immutable
version. All grammar and fixture notation below is non-runnable notation, not
an executable example.

## 1. Normative language and terminology

The terms **MUST**, **MUST NOT**, **REQUIRED**, **SHALL**, **SHALL NOT**,
**SHOULD**, **SHOULD NOT**, and **MAY** express the strength of a requirement.

The following terms have fixed meanings:

* **Source** is the exact input byte sequence supplied to a parse operation. A
  source can be a byte slice, a bounded reader result, or a file read through a
  filename API.
* **Source byte** is one byte of the source, addressed by a zero-based byte
  offset. Source-byte accounting includes a leading BOM.
* **Scalar** is one Unicode scalar value represented by one valid UTF-8 byte
  sequence. Surrogate code points are not scalars.
* **Delimiter** is the mode-specific field separator. It is comma in CSV and
  horizontal tab in TSV.
* **Quote** is the ASCII double quote, `U+0022`. It is not a general escape
  character.
* **BOM** is the three-byte UTF-8 sequence `EF BB BF`, decoded as `U+FEFF`
  when it is not the one optional leading marker.
* **Physical line** is the source segment between two structural line endings,
  or between a structural line ending and the end of source. A physical line
  can contain part of a quoted field.
* **Line ending** is `LF`, byte `0A`, or `CRLF`, bytes `0D 0A`. A bare `CR`,
  byte `0D` not immediately followed by `0A`, is never a line ending.
* **Record** is one or more fields terminated by a structural line ending or,
  for the final record, by end of source. A record is nonempty in the field
  sense, but its fields may have empty semantic strings.
* **Field** is one quoted or unquoted source field. An empty unquoted field is
  permitted only in a record that has a delimiter context. A quoted empty
  field is written `""`.
* **Source record index** is the zero-based index of a parsed source record,
  including a header record when one is present.
* **Data-row index** is the zero-based index of a semantic data row. It does
  not include a header record.
* **Source field index** is the zero-based field position within one source
  record, before ragged recovery.
* **Column index** is the zero-based effective semantic column position. Header
  names and semantic cells use this index.
* **Decoded cell bytes** are the UTF-8 bytes of a field's decoded scalar
  sequence. A doubled quote contributes one quote and a quoted `CRLF`
  contributes one `LF` before this count is charged.
* **Canonical bytes** are the deterministic bytes produced from AST-level
  semantic data. **Identity bytes** are the original source bytes retained by
  an unmodified CST/`SourceTree`. They are separate results.

## 2. Mode registry and selection

CSV and TSV share this specification except for their registered delimiter and
the horizontal-tab rule in section 4. A concrete mode is always known before
lexical parsing begins.

The extension registry is separate from the lexical grammar:

* A filename API resolves `.csv` to CSV and `.tsv` to TSV, case-insensitively,
  only when explicit `ModeAuto` is selected.
* `ModeAuto` is accepted only by a filename API. Byte and reader APIs MUST
  reject it before parsing because they have no filename from which to resolve
  a mode.
* An unknown extension with `ModeAuto` is `invalid-mode`.
* An explicitly selected concrete mode wins over the filename extension for a
  file API. It accepts the caller's filename without content sniffing.
* No API selects a mode by inspecting the first delimiter or any other source
  bytes.

The effective mode stored in an AST-level `Table` or CST/`SourceTree` is `csv`
or `tsv`, never `auto`. Canonical encoding also requires a concrete target mode.

The API zero-value option contract is fixed: CSV mode, header absent, and
`RaggedError` strict width checking. Zero does not select auto mode and does
not select unlimited work. Header-present mode, TSV mode, and either recovery
policy are explicit selections.

## 3. Source decoding and character policy

### 3.1 Raw-byte decoding

The parser MUST consume source bytes directly. A host text reader MUST NOT
normalize line endings, remove a BOM, apply Unicode normalization, or replace
invalid bytes before the table parser sees them.

At source byte offset zero, the exact sequence `EF BB BF` MAY occur as one
leading BOM, and the parser MUST recognize and consume it before grammar
parsing. It is absent from the semantic value of the first field. A source
containing only that BOM is the empty table. The BOM still counts toward input,
retained-source, and source byte positions.

Only the first three bytes at offset zero have BOM-marker meaning. Every
subsequent `EF BB BF` sequence, including a second such sequence after a
leading BOM, decodes to the ordinary scalar `U+FEFF`. It is data subject to the
usual field rules and is never removed or normalized. Thus a later `U+FEFF`
can be part of an unquoted or quoted field. A semantic value that begins with
`U+FEFF` is representable without loss when it is quoted in a position where
the canonical output would otherwise begin with the BOM bytes; see section 9.1.

After leading-BOM handling, every source byte sequence MUST decode as valid
UTF-8 scalar bytes. Invalid sequences are rejected as `invalid-utf8` before an
AST-level `Table` or CST/`SourceTree` is published.

The following byte grammar defines valid UTF-8 scalar bytes. Each alternative
decodes to exactly one scalar. The ranges are inclusive and are written in
hexadecimal byte notation.

```text
valid-utf8-scalar-bytes =
      %x00-7F
    | %xC2-DF %x80-BF
    | %xE0 %xA0-BF %x80-BF
    | %xE1-EC %x80-BF %x80-BF
    | %xED %x80-9F %x80-BF
    | %xEE-EF %x80-BF %x80-BF
    | %xF0 %x90-BF %x80-BF %x80-BF
    | %xF1-F3 %x80-BF %x80-BF %x80-BF
    | %xF4 %x80-8F %x80-BF %x80-BF
```

This grammar rejects overlong encodings, UTF-8 encodings of surrogate code
points, code points above `U+10FFFF`, isolated continuation bytes, and
truncated sequences. The parser MUST NOT treat invalid bytes as replacement
characters.

### 3.2 Controls, delimiters, and normalization

The following scalar classes are relevant to control-character handling in this
specification:

* C0 is `U+0000` through `U+001F`.
* DEL is `U+007F`.
* C1 is `U+0080` through `U+009F`.

Outside the explicit structural or mode-specific cases below, C0 and DEL
scalars MUST NOT occur as data. C1 scalars are valid ordinary data and MUST
NOT be rejected merely because they are in the C1 range. The following rules
govern the C0 members that have special handling:

1. `LF`, `U+000A`, is a structural line ending outside quotes and a preserved
   line-feed scalar inside a quoted field.
2. `CR`, `U+000D`, is accepted only as the first byte of `CRLF`. Inside a
   quoted field, `CRLF` contributes one semantic `LF`. Outside quotes, the
   `CRLF` token is a record ending. A bare `CR` is always `invalid-record`.
3. Horizontal tab, `U+0009`, is the TSV delimiter outside quotes and is
   permitted as quoted TSV data. In CSV, horizontal tab is rejected as
   `invalid-control` wherever data would otherwise be accepted, including
   inside a quoted field.

The TSV delimiter is structural outside quotes, so an unquoted tab separates
fields. The CSV delimiter is structural outside quotes, so an unquoted comma
separates fields. A delimiter is ordinary data inside a quoted field. A comma
in TSV unquoted data is ordinary data, and a tab in CSV is not ordinary data.

All other accepted scalars are preserved exactly as decoded. No Unicode
normalization, case folding, locale conversion, trimming, whitespace folding,
or other scalar rewriting is applied. Visually similar but differently
encoded scalar sequences remain different strings. The only line-ending
conversion is the specified semantic conversion of quoted `CRLF` to one
`LF`, followed by canonical LF output.

The format has no comments, comment markers, escape sequences, formulas,
imports, interpolation, directives, type inference, null-marker convention,
environment lookup, network lookup, or code execution. A backslash has no
quoting meaning. Cells remain strings; values such as `30`, `true`, and the
empty string are not converted to numbers, booleans, or null.

## 4. Grammar

### 4.1 EBNF notation

The grammar is parameterized by `D`. Substitute `D = %x2C` for CSV and
`D = %x09` for TSV. `%xNN` denotes one byte in hexadecimal notation. `ε`
denotes no bytes. The scalar-class productions below are predicates over a
decoded valid scalar, not host-language regular expressions.

```text
BOM                    = %xEF %xBB %xBF ;
DQUOTE                 = %x22 ;
LF                     = %x0A ;
CR                     = %x0D ;
CRLF                   = CR LF ;
record-ending          = LF | CRLF ;
line-break             = LF | CRLF ;

complete-input(D)      = empty-input | nonempty-input(D) ;
empty-input            = ε | BOM ;
nonempty-input(D)      = [ BOM ] record(D)
                         { record-ending record(D) }
                         [ record-ending ] ;

record(D)              = singleton-empty-field
                       | nonempty-field(D) { D field(D) }
                       | empty-first-record(D) ;

singleton-empty-field = quoted-empty-field ;

empty-first-record(D)  = empty-field D field(D) { D field(D) } ;
field(D)               = quoted-field | unquoted-field(D) ;
empty-field            = quoted-empty-field | empty-unquoted-field ;
empty-unquoted-field   = ε ;
nonempty-field(D)      = quoted-nonempty-field | unquoted-nonempty-field(D) ;

quoted-field           = DQUOTE { quoted-item } DQUOTE ;
quoted-empty-field     = DQUOTE DQUOTE ;
quoted-nonempty-field  = DQUOTE quoted-item { quoted-item } DQUOTE ;
quoted-item            = escaped-quote | quoted-data(D) | line-break ;
escaped-quote          = DQUOTE DQUOTE ;

unquoted-field(D)      = { unquoted-char(D) } ;
unquoted-nonempty-field(D)
                       = unquoted-char(D) { unquoted-char(D) } ;
```

`empty-unquoted-field` is not a standalone record. The `record` productions
permit it only after a delimiter or as the first field of a record that has a
delimiter. Consequently, a blank physical line has no matching `record`.
The `singleton-empty-field` production is the sole `record` path for a
one-field empty record, so the spelling `""` derives exactly once as a valid
singleton empty record. A record such as `,`, `a,`, or `,a` has at least two
fields and may contain empty unquoted fields at delimiter positions.

The scalar classes used by the grammar are:

```text
ordinary-scalar      = valid scalar other than:
                       U+0000..U+001F, U+007F, U+0022,
                       U+000A, U+000D ;

quoted-data(csv)     = ordinary-scalar ;
quoted-data(tsv)     = ordinary-scalar | U+0009 ;

unquoted-char(csv)   = ordinary-scalar other than U+002C ;
unquoted-char(tsv)   = ordinary-scalar other than U+0009 ;
```

The notation `U+0000..U+001F` includes horizontal tab, LF, and CR. C0 members
are handled only by the explicit structural productions or the TSV
`quoted-data` exception, and DEL is never ordinary data. C1 scalars are
included in `ordinary-scalar` and are accepted in either mode, subject to the
delimiter and quote productions. A scalar that is not in one of the
productions is not silently accepted as ordinary text.

### 4.2 Grammar consequences

The grammar has these consequences in both modes:

* A source of zero bytes and a source containing only the permitted leading BOM
  are valid empty tables. They have no header record, no columns, and no rows.
* A nonempty source begins with a record and therefore cannot begin with LF,
  CRLF, or a bare CR. A second line ending cannot begin a record either. Blank
  physical lines are rejected, not skipped.
* A final record MAY omit its record ending. A source ending immediately after
  a closing quote is valid. A source ending while in a quoted field is
  `unterminated-quoted-field`.
* LF and CRLF inside a quoted field are field content. A CRLF there decodes to
  one LF. A CR not followed immediately by LF is invalid even inside quotes.
  A line ending inside a quoted field is not a blank record, even when the
  physical line segment around it has no other scalar.
* A quote in an unquoted field is invalid. After a closing quote, only a
  doubled quote, delimiter, line ending, or EOF is valid. A quote is never
  ordinary unquoted data.
* Empty quoted and empty unquoted fields decode to the same semantic string
  when both spellings are permitted. They are still different source
  spellings for identity rendering.

## 5. Deterministic byte and state transitions

The transition machine below is normative. An implementation MAY use a
different internal design only if its observable transitions, commits,
positions, errors, and limits are equivalent.

The machine consumes raw bytes and decodes one scalar at a time. BOM handling
is a special raw-byte transition. A `CR` transition performs the lookahead
defined below before it commits anything. `Start` is used both at the beginning
of source and immediately after a committed record. The machine keeps the
context values `records_committed`, `fields_committed`, and whether the current
record has started. `FieldStart` can therefore distinguish a record with zero
fields from an empty field after a delimiter.

### 5.1 Main transitions

| State | Next input | Required action | Next state or result |
|---|---|---|---|
| `Start` at byte offset zero | `BOM` | Consume `EF BB BF`; record its source span; advance source position as one scalar; do not create a field value | `Start` |
| `Start` | EOF with no committed or open record | Accept zero-byte or BOM-only empty table | `EOF`, success |
| `Start` | EOF after a committed record | Accept the completed input. A trailing record ending does not begin a new record | `EOF`, success |
| `Start` | Any other valid scalar | Begin a new record without consuming a field token | `FieldStart` |
| `FieldStart` with any field context | `DQUOTE` | Consume the opening quote and begin a quoted field | `Quoted` |
| `FieldStart` with any field context | `D` | Commit an empty unquoted field before the delimiter; check field limits before the commit | `FieldStart` |
| `FieldStart` with zero fields | `LF` | Recognize a blank physical line | `invalid-record` |
| `FieldStart` with one or more fields | `LF` | Commit the pending empty unquoted field, then commit the record | `Start` |
| `FieldStart` with zero fields | `CR` | Perform CR lookahead; a valid CRLF is still a blank physical line | `invalid-record` |
| `FieldStart` with one or more fields | `CR` | Perform CR lookahead; on CRLF commit the pending empty field and then the record | `Start` |
| `FieldStart` with one or more fields | EOF | Commit the pending empty field and its final record | `EOF`, success |
| `FieldStart` | Allowed ordinary scalar | Start an unquoted field and append the scalar after limit checks | `Unquoted` |
| `FieldStart` | C0 or DEL scalar not covered above | Do not append the scalar | `invalid-control` |
| `Unquoted` | `D` | Commit the unquoted field after limit checks; the delimiter starts the next field | `FieldStart` |
| `Unquoted` | `LF` | Commit the field and then the record | `Start` |
| `Unquoted` | `CR` | Perform CR lookahead; on CRLF commit the field and then the record | `Start` |
| `Unquoted` | `DQUOTE` | Reject the quote transition | `invalid-quote` |
| `Unquoted` | Allowed ordinary scalar | Append the scalar after cell and total-cell limit checks | `Unquoted` |
| `Unquoted` | C0 or DEL scalar not covered above | Do not append the scalar | `invalid-control` |
| `Quoted` | `DQUOTE` | Treat the quote as a possible closing quote; do not append it yet | `AfterQuote` |
| `Quoted` | `LF` | Append one `U+000A` semantic scalar and update the physical position | `Quoted` |
| `Quoted` | `CR` | Perform CR lookahead; on CRLF append one `U+000A` semantic scalar | `Quoted` |
| `Quoted` | Allowed `quoted-data(D)` scalar | Append the scalar after cell and total-cell limit checks | `Quoted` |
| `Quoted` | C0 or DEL scalar not covered above | Do not append the scalar | `invalid-control` |
| `AfterQuote` | `DQUOTE` | Append one `U+0022` semantic scalar for the doubled quote | `Quoted` |
| `AfterQuote` | `D` | Commit the quoted field; the delimiter starts the next field | `FieldStart` |
| `AfterQuote` | `LF` | Commit the quoted field and then the record | `Start` |
| `AfterQuote` | `CR` | Perform CR lookahead; on CRLF commit the quoted field and then the record | `Start` |
| `AfterQuote` | EOF | Commit the quoted field and its final record | `EOF`, success |
| `AfterQuote` | Any other valid scalar | Reject a stray scalar after a closing quote, including a C0, DEL, or C1 scalar that is not a permitted follower | `invalid-quote` |
| `Quoted` | EOF | No closing quote was committed | `unterminated-quoted-field` |

An `AfterQuote` delimiter or line ending is a structural token, not field
content. A quote pair in `Quoted` is not two semantic quotes: the first enters
`AfterQuote`, and the second appends exactly one quote and returns to `Quoted`.

At source offset zero, the `Start` BOM transition precedes the ordinary scalar
transition. At every later offset, `EF BB BF` is decoded as `U+FEFF` and is
classified by the current state. A later `U+FEFF` after `AfterQuote` is not a
valid follower and therefore produces `invalid-quote`.

### 5.2 EOF and CR lookahead

`EOF` means that the bounded source has ended normally, not that a reader
failed. The final field and record are committed at EOF only when the machine
is in `Unquoted`, `AfterQuote`, or `FieldStart` with at least one already
committed field. EOF in `Start` accepts the empty table or the completed input.
EOF in `Quoted` is `unterminated-quoted-field`. EOF immediately after a bare
CR is handled by the CR rule and is `invalid-record`.

When a state sees `CR`, it enters `CR lookahead` without treating CR as data:

| CR lookahead input | Action | Result |
|---|---|---|
| Next raw byte is `0A` and the byte is within the input limit | Consume the two-byte `CRLF` token as one line ending and apply the originating state's commit or quoted-content action | Valid structural transition |
| Next raw byte exists and is not `0A` | Do not consume it for grammar purposes; report the CR at its own offset | `invalid-record` |
| Normal source ends before a next byte | Report the CR at its own offset | `invalid-record` |
| The bounded reader reports an I/O error while looking ahead | Do not convert the reader error into a source error | `io-failure` |
| Reading the next byte would exceed `max_input_bytes` | Stop before reading that byte | `resource-limit` for `max_input_bytes` |

The CR lookahead is used in `FieldStart`, `Unquoted`, `Quoted`, and
`AfterQuote`. It makes bare CR `invalid-record` both outside and inside quoted
fields. It also makes a CRLF at record start a blank physical line rather than
an empty record.

### 5.3 Commit points and publication

The following commit points are fixed:

1. An unquoted or quoted field commits when a delimiter, structural line
   ending, or permitted EOF follows it. An empty unquoted field commits only
   at a delimiter, line ending, or EOF after a delimiter has already created
   its field context. Before that field commit, `max_fields_per_record` is
   checked before `max_total_fields`; after both checks pass, the total-field
   counter is advanced immediately. This is a source-accounting commit, not
   semantic publication. It counts fields in the current record even when a
   later record-level check fails, including header fields, empty fields, and
   fields later discarded by ragged truncation.
2. A record commits after its final field commits at LF, CRLF, or permitted
   final EOF. The source record index is assigned at this point. This is also
   an accounting point, not publication of an AST-level row or `Table`/`SourceTree` value.
3. At record commit, record limits, header or row semantics, and ragged policy
   are checked in the order in section 5.4. Decoded-cell limits have already
   been checked before each decoded scalar append. A record is not exposed if
   any check fails.
4. An AST-level `Table` or CST/`SourceTree` is published only after the complete
   source has been validated. A failed parse MUST publish neither a partial
   `Table` nor a partial `SourceTree`, even though source-field and other parser
   accounting may already have occurred.

Ragged truncation does not delete bytes or fields from the CST/`SourceTree`. It
   changes only the semantic row published after the source record commits.

### 5.4 Error precedence

For a fixed source, options, and finite limits, the first applicable outcome is
deterministic. Precedence is:

1. API argument, mode, filename-extension, and representation validation
   occurs before source parsing. Companion-file syntax is validated before a
   fixture case is executed.
2. A reader or file operation failure is reported as `io-failure`. A source
   byte that would exceed `max_input_bytes` is not consumed. The input limit is
   checked before byte decoding.
3. At a source cursor, UTF-8 scalar decoding occurs before ordinary data
   classification, except that CR lookahead examines the next raw byte only to
   determine whether it is `0A`.
4. State-specific structural transitions are applied before generic control
   classification. Therefore a bare CR is `invalid-record`, a blank physical
   line is `invalid-record`, and an illegal quote transition is
   `invalid-quote`, not a generic `unexpected-token`.
5. Cell-byte and total-cell-byte limits are checked before appending a decoded
   scalar. CST metadata and retained-source limits are checked before
   retaining their next unit or byte.
6. At a field syntax commit, `max_fields_per_record` is checked before
   `max_total_fields`, and a successful check advances the total-field count
   before any later record-level validation. At a record commit, `max_records`
   is checked before `max_data_rows` and `max_columns`; header-byte accounting
   is checked before a header record is published and is charged before
   retaining or appending each header source byte. A limit failure at a field
   or record commit point is `resource-limit` before header,
   duplicate-column, or row-width validation at that same point.
7. Header validity and duplicate names are checked before row-width policy for
   subsequent records. A row-width mismatch is checked before reading the next
   source byte.
8. Canonical output limits are checked against the complete canonical byte
   count before output allocation or the first write. A writer failure after a
   permitted write is `output-failure`, never `resource-limit`.

The byte offset of an earlier committed semantic error remains authoritative;
the parser does not read ahead to search for a later source error. Error
diagnostic retention itself is subject to the diagnostic limits in section 7.
When retaining a diagnostic would exceed `max_diagnostics` or
`max_diagnostic_bytes`, the operation reports `resource-limit` with the
exhausted limit, replacing the underlying error. That resource-limit
diagnostic for the diagnostic-budget failure is exempt from both diagnostic
budgets and is reported without retention.

## 6. AST-level semantic table

### 6.1 Table fields and empty input

The effective AST-level table consists of these ordered semantic fields:

```text
mode:            "csv" or "tsv"
header_present:  boolean
columns:         ordered list of strings
rows:            ordered list of ordered lists of strings
ragged:          policy and structured recovery metadata
```

`ragged` is table metadata, not a cell type. A native API MAY expose the
fields through different language names, but it MUST expose equivalent values.

Zero bytes and BOM-only input produce:

```text
mode:            selected concrete mode
header_present:  false
columns:         []
rows:            []
ragged.policy:   selected ragged policy
ragged arrays:   empty
```

Selecting header-present mode does not create a header record in an empty
source. A header-present source with one valid header record and no following
records has `header_present=true`, zero rows, and a column count equal to the
header width.

In header-present mode, `columns` is the ordered header-name list. In
header-absent mode, `columns` is `[]` because the library does not invent
column names. The effective column count is still exposed by indexed AST-level
APIs: it is the header width in header-present mode, the first data-record
width in nonempty header-absent mode, and zero for an empty headerless table.
Column count is derived from these rules and is not an extra `/columns` name
entry in the `.expected.values` companion.

All semantic cells and column names are strings. An empty string is a valid
cell value and is not null or missing. No typed projection changes parse
validity.

### 6.2 Header policy and indexes

Header intent is explicit:

* `HeaderPresent` interprets source record index zero as the header record. It
  is not a data row. Each decoded header name MUST be nonempty, and names MUST
  be unique under exact scalar-sequence comparison. There is no trimming, case
  folding, or Unicode normalization. An empty header name is `invalid-header`;
  a repeated name is `duplicate-column`.
* `HeaderAbsent` treats every source record as a data row and exposes indexed
  cells. It does not create names such as `column1`.
* `HeaderAuto` and content-based header inference are not part of either
  immutable specification.

The header record has source record index zero when present. A header field uses
its source field index and becomes semantic column index of the same number.
For a header-present data row, source record index is data-row index plus one.
For a header-absent table, source record index and data-row index are the same.
Diagnostics use source record and source field indexes, both zero-based, when
they are known. Semantic `/rows/N` paths and recovery events use data-row index
`N`, also zero-based.

### 6.3 Ragged-row policy and metadata

The expected width is the header width in header-present mode, or the first
data-record width in header-absent mode. A first record always contains at
least one field. The default API policy is strict `RaggedError`; a caller MUST
select or receive one of these concrete policies:

| Policy | Missing fields | Extra fields | Semantic result |
|---|---|---|---|
| `RaggedError` (`error`) | Reject with `invalid-row-width` | Reject with `invalid-row-width` | No AST-level table is published |
| `RaggedPadEmpty` (`pad-empty`) | Synthesize empty string cells | Reject with `invalid-row-width` | Every accepted row has expected width |
| `RaggedTruncate` (`truncate`) | Reject with `invalid-row-width` | Discard extra source fields | Every accepted row has expected width |

Header records are not subject to data-row recovery. Recovery metadata is
ordered by source encounter order and records only accepted recovery:

* A synthesized event has data-row index `row` and effective destination
  `column`. Its exact shape is `{row,column}`.
* A discarded event has data-row index `row`, logical `column`, and original
  `source_field`. Its exact shape is `{row,column,source_field}`. Under the
  current suffix-only truncation rule, `column` equals `source_field` for an
  extra field. Both values are retained in the stable shape.
* The first missing column is reported first and columns increase for later
  synthesized events. Extra fields are reported in source-field order.
* A `RaggedPadEmpty` row with extra fields and a `RaggedTruncate` row with
  missing fields are rejected and produce no recovery events in a published
  AST-level table.
* Discarded fields remain in identity bytes and are decoded and charged for
  source-field and cell limits before they are discarded. Canonical encoding
  uses the resulting semantic rows and does not re-emit them.

### 6.4 Equality

String equality compares decoded Unicode scalar sequences exactly, including
length and order. It does not compare source UTF-8 spelling, quote choices,
line endings, BOM presence, or discarded source bytes.

The observable equality relations are:

* **Content equality** requires equal effective `header_present`, equal
  ordered `columns`, equal row count, equal width of every row, and equal cell
  strings at every row and column index. It ignores mode, source spelling,
  and ragged recovery metadata.
* **Format-sensitive equality** requires content equality and equal concrete
  `mode`.
* **Policy-sensitive equality** requires content equality, equal effective
  ragged policy, and equal ordered synthesized and discarded event arrays.
* **Full equality** requires both format-sensitive
  equality and policy-sensitive equality. No semantic equality relation
  compares source bytes.

Canonical roundtrip uses content equality and, when reparsed with the same
concrete mode, format-sensitive equality. Recovery events describe the source
operation and are not provenance that canonical bytes can preserve. Thus a
canonical reparse of a padded or truncated source has the same semantic rows
but normally has empty recovery arrays. Policy-sensitive equality remains
available for comparing two source-derived AST-level tables, not for requiring
canonical bytes to carry discarded-source history.

## 7. Diagnostics

### 7.1 Stable categories

The complete stable category set is:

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

The source parser uses the categories as follows:

| Category | Normative condition |
|---|---|
| `invalid-utf8` | Source bytes do not form a valid UTF-8 scalar sequence after leading-BOM handling |
| `invalid-quote` | Quote in an unquoted field, a stray scalar after a closing quote, or another forbidden quote transition |
| `unterminated-quoted-field` | EOF is reached in `Quoted` without a closing quote |
| `invalid-control` | C0 or DEL is used as data, including CSV horizontal tab data; C1 is not rejected merely for being C1 |
| `invalid-record` | A blank physical line or a bare CR occurs, both inside and outside quoted fields |
| `invalid-header` | A header name decodes to the empty string |
| `duplicate-column` | Two header names have equal decoded scalar sequences |
| `invalid-row-width` | A record width violates the selected ragged policy |
| `resource-limit` | A named finite limit would be exceeded |

`invalid-mode` is for mode selection, filename-extension resolution, or a
concrete canonical target mismatch. An API reports an invalid mode/value
combination with this category; a malformed shared companion is instead a
hard fixture-suite failure. `unexpected-token` is reserved for an
unexpected token in an API or companion representation whose own grammar is
being parsed. It is not a catch-all source syntax category. In particular,
malformed quotes, controls, records, headers, and row widths use the specific
categories above.

`io-failure` is for a reader, file, or other input operation that reports an
I/O failure, including a reader failure during CR lookahead. `output-failure`
is for a writer or output operation that fails after a permitted output
operation has been attempted. `unsupported-representation` is for an API
representation that the operation does not support, such as an unsupported
host or AST/CST representation. `invalid-mode`, `unexpected-token`,
`io-failure`, `output-failure`, and `unsupported-representation` are API or
companion-layer categories for the shared static source suite: static `.csv`
and `.tsv` source bytes cannot directly trigger them. Native and API tests
MUST cover those cases without assigning them to a source parser error.

### 7.2 Source positions

The complete source position group is REQUIRED for a diagnostic produced while
parsing source with category `invalid-utf8`, `invalid-quote`,
`unterminated-quoted-field`, `invalid-control`, `invalid-record`,
`invalid-header`, `duplicate-column`, or `invalid-row-width`. API- and
companion-layer diagnostics may omit the group only when their operation has
no source position.

Where a source position group is required or supplied, it has these stable
fields:

* `byte_offset` is a zero-based offset in the original source bytes and is the
  authoritative position for slicing and limit accounting.
* `byte_length` is the nonnegative number of original source bytes in the
  reported span. A limit detected before consuming the next input byte and an
  EOF error use length zero. A malformed UTF-8 report points to the first byte
  that cannot participate in a valid scalar and uses length one.
* `line` is a one-based physical line number. LF and CRLF each advance the line
  number once, including line endings inside quoted fields.
* `column` is a one-based source scalar column on that physical line. Ordinary
  scalars, delimiters, and quotes each occupy one column. A structural LF or
  CRLF is located at the current column and then starts the next line. The CRLF
  pair is one structural token with the start position of its CR; neither byte
  starts a second column. EOF is located at the next source position after all
  consumed scalars and line endings.

The leading BOM is explicitly counted as one source scalar column for
diagnostics. It has `byte_offset=0`, `byte_length=3`, `line=1`, and `column=1`.
The first source scalar after it is on line one at column two. The BOM is still
absent from semantic cells. A BOM-only source is valid and therefore has no
error position.

For a source error, the position group `byte_offset`, `byte_length`, `line`,
and `column` is present as a complete group whenever the category rules above
require it. `record` and `field`, when present, are zero-based source record
and source field indexes. Neither index may appear without the complete
position group, and a `field` index requires a `record` index.

An `invalid-row-width` diagnostic identifies the first byte of the offending
record with its main position group. Its `byte_length` spans from that byte
through the last byte belonging to the record's fields, excluding the
structural record ending. At end of source, the span ends at end of source. A
trailing empty field is included through its delimiter, which is the last
source byte before the record ending. `record` is REQUIRED and is the source
record index. `expected_width` and `actual_width` are REQUIRED. When
`actual_width` is greater than `expected_width`, `field` is REQUIRED and is
`expected_width`, the source field index of the first extra field. When
`actual_width` is less than `expected_width`, there is no extra field and
`field` MUST be omitted.

For a source `invalid-header`, the complete position group identifies the
offending header field or source cursor, and `record=0` and the offending
`field` index are REQUIRED. For a source `duplicate-column`, the complete main
position group identifies the second header-name occurrence, with
`record=0` and its source `field` index. It MUST also include the complete
first-occurrence group `first_byte_offset`, `first_byte_length`, `first_line`,
and `first_column`. Both duplicate occurrences use their original field
spans, excluding the surrounding delimiter and record ending.

Limit errors identify the exhausted limit. Row-width errors identify expected
and actual widths. Diagnostic messages, if a language API exposes them, are
bounded contextual text and are not stable fixture fields. They MUST NOT
contain complete source data, environment data, or secrets.

## 8. Finite limits

Every parse, lossless parse, canonical encode, reader operation, and host
projection has finite budgets. The following names are stable and are the
exact names permitted in `.limits` companions:

| Limit name | Unit and charge |
|---|---|
| `max_input_bytes` | Raw source bytes consumed, including a leading BOM. A reader stops before consuming a byte that would exceed the value. |
| `max_records` | Source records syntactically committed, including a header record. Empty input commits zero records. |
| `max_data_rows` | Semantic data rows committed after header interpretation. A header is not a data row. |
| `max_fields_per_record` | Source fields in one record, including empty and later-discarded fields. |
| `max_total_fields` | Source fields whose syntax has committed so far across the operation, including fields in the current record, header fields, empty fields, and fields later discarded by truncation, even when later header or row-width validation fails. |
| `max_columns` | Effective semantic column count established by the header or first data record. |
| `max_header_bytes` | Raw source bytes belonging to the header record, excluding the leading BOM and including its source record ending when present. |
| `max_cell_bytes` | Decoded UTF-8 bytes in one source field value, after doubled-quote and quoted-CRLF decoding. |
| `max_total_cell_bytes` | Sum of decoded UTF-8 bytes for all source field values, including header values and values later discarded by ragged truncation. |
| `max_retained_source_bytes` | Original source bytes retained by a CST/`SourceTree`, including a retained leading BOM. |
| `max_syntax_metadata_units` | Logical retained CST metadata entries: one BOM-marker entry when present, one record-boundary entry per source record (including a final EOF boundary), one source-field-span entry per source field, one quote-span entry per quoted field, one doubled-quote-span entry per doubled quote, and one line-ending-spelling entry per source LF or CRLF. |
| `max_diagnostics` | Retained structured diagnostic records for one operation. |
| `max_diagnostic_bytes` | UTF-8 bytes of the retained stable diagnostic fields (category, source position group, indexes, and details) plus any bounded text for one operation. |
| `max_canonical_output_bytes` | Canonical output bytes, including a final LF when output is nonempty. |

The CST metadata unit definition is representation-independent. An
implementation MAY retain additional private state, but it MUST charge the
logical entries needed to provide the CST/`SourceTree` contract before retaining
each such entry. AST-only parsing need not retain CST metadata that it
does not expose.

`max_syntax_metadata_units` remains the stable public and fixture key. Its
charge is CST metadata, even though the historical key uses the word
`syntax`; it is not an AST-level cell or string budget.

The initial source parser is fail-fast and retains at most one diagnostic, so
a positive shared source fixture cannot exceed `max_diagnostics`.
Multi-diagnostic retention operations and exact `max_diagnostics` boundaries
are native/API-only.

Finite defaults are API-owned. This specification defines limit names, units,
and accounting, while plan 020 publishes the exact finite default for every
applicable named limit. Every public operation then supplies the
published finite default for each applicable budget, and its API documentation
identifies those defaults. An absent or zero API limit selects its documented
finite default; zero is never unlimited. Explicit configured limits MUST be
positive finite values. Negative or otherwise non-finite API values are
rejected before source parsing.

All count, byte, span, multiplication, and addition arithmetic MUST be checked
for overflow. Limits are checked before allocation, pre-allocation, append,
row or field publication, source retention, metadata retention, diagnostic
retention, and output write. A limit failure identifies the named budget as
`resource-limit`. A parser MUST NOT read an entire oversized reader source just
to discover an input-byte violation. Bounded readers and lookahead MUST stop
before consuming a byte beyond `max_input_bytes`.

## 9. Canonical encoding

Canonical encoding is a deterministic function of a valid AST-level `Table`
and a concrete mode. It does not use identity bytes as a shortcut.

### 9.1 Canonical field and record spelling

The encoder MUST:

1. Emit valid UTF-8 scalar bytes without a leading BOM marker.
2. Emit the header record when `header_present` is true, followed by rows in
   semantic order. Emit no header when it is false.
3. Use the mode delimiter between fields and `LF`, byte `0A`, between records.
4. Encode a field unquoted when its string contains no mode delimiter, quote,
   or `U+000A`, and when doing so does not create a leading BOM marker at the
   beginning of the complete output.
5. Quote a field when it contains the mode delimiter, `U+0022`, or `U+000A`.
   A TSV field containing horizontal tab is therefore quoted. A CSV field
   containing horizontal tab is not representable and is rejected as
   `invalid-control`, even if quoted.
6. When a field is quoted, emit an opening and closing ASCII double quote,
   double every interior quote, and emit semantic LF scalars as raw LF bytes
   inside the quotes. Backslash and other ordinary scalars are emitted without
   escape notation.
7. Quote a singleton empty field. An empty field in a record with two or more
   fields MUST be emitted as zero bytes between delimiters. A one-field empty
   row MUST be emitted as `""`, because an unquoted empty line is not a valid
   record. The field-count distinction is determined from the semantic record
   being emitted, not from source spelling.
8. Quote the first field of the first emitted record when its first semantic
   scalar is `U+FEFF` and it would otherwise make the output begin with
   `EF BB BF`. This preserves a semantic leading `U+FEFF` as data rather than
   allowing the parser to consume it as the optional source BOM.
9. Emit exactly one final LF byte for every nonempty canonical AST-level table. The
   final LF is the record ending, not an additional blank physical line. Emit
   zero bytes for the empty AST-level table with no header and no rows.

An encoder MUST reject a semantic cell or header name containing any C0 scalar
other than LF, except that horizontal tab is permitted in a TSV semantic value.
It MUST reject horizontal tab in a CSV semantic cell or header name, and it
MUST reject any DEL or CR scalar. A semantic CR is not a valid table cell
scalar because canonical output has no spelling for a bare CR. C1 scalars
are valid semantic data and MUST NOT be rejected merely because they are C1.
A permitted TSV horizontal tab is quoted as the TSV delimiter. These failures
are not silently escaped or replaced. A valid AST-level table with a header has at least one
nonempty unique column name. Accepted rows have the effective width required by
their table policy.

The canonical output is valid under the selected concrete mode and the same
header interpretation. Canonical output for an AST-level table with discarded ragged
fields contains only the resulting semantic rows. Canonical output for padded
rows contains the synthesized empty cells as ordinary semantic cells. Source
BOM presence, CRLF spelling, final-newline choice, unnecessary quotes, and
discarded source fields are not preserved by canonical encoding.

### 9.2 Roundtrip and idempotence

For a valid AST-level table `D` and its concrete mode, canonical encoding
and reparsing MUST satisfy:

```text
canonical(D) -> bytes
parse(bytes, same concrete mode, same header policy) -> D'
content-equal(D, D')
format-equal(D, D') when the same concrete mode is used
canonical(D') == bytes
```

The notation is a conformance relation, not runnable code. The recovery-event
provenance exception is defined in section 6.4. Canonical encoding is therefore
idempotent even when a source-derived AST-level table had padding or discarded fields.
The empty AST-level table roundtrips as zero bytes, including when header-present was
selected for the original empty source, because its effective header state is
false.

`max_canonical_output_bytes` is checked against the complete canonical byte
count before allocating an output buffer or writing a byte. The initial
byte-returning canonical operation is all-or-nothing: it MUST return a
complete byte result only after the full count and all encoding checks succeed,
and it MUST return no canonical result on failure. It MUST NOT mutate the
AST-level table.

Any future writer API MUST precompute and check the complete canonical byte
count before its first write. If the writer then fails or short-writes, it MAY
have received a partial canonical prefix. That failure is always
`output-failure`, never `resource-limit`, and it MUST NOT mutate the
AST-level table.

## 10. CST, lossless parsing, and identity

AST-level `Table` and CST/`SourceTree` are distinct representations:

* An AST-level `Table` owns the effective mode, header state, ordered columns,
  ordered rows, string cells, ragged policy, and recovery metadata. It does
  not promise to reproduce source spelling.
* A CST/`SourceTree` owns, or safely copies, the bounded original
  source and the metadata needed to map records and fields to it. Its metadata
  includes BOM state, record and field spans, quote and doubled-quote spans,
  original line-ending spelling, and source positions where the API exposes
  them.

`IdentityBytes` is available only from an unmodified CST/`SourceTree` and MUST
equal the original source byte-for-byte. This includes a leading BOM, CRLF or
LF spelling, a missing final newline, quote choices, multiline quoted-field
spelling, and source fields discarded by `RaggedTruncate`. A caller's later
mutation of input storage MUST NOT change retained identity bytes.

There is no identity sidecar. The source `.csv` or `.tsv` file itself is the
only identity value. An `.identity` companion is neither required nor accepted.
Canonical bytes are not identity bytes, and identity rendering MUST NOT
canonicalize the source. A failed parse publishes no CST/`SourceTree` and no
partially accepted identity.

## 11. Shared specification fixtures

### 11.1 Categories and source pairing

The shared fixture root has exactly these direct mode directories. Each mode
directory has exactly the four category directories shown:

```text
tests/fixtures/spec/
├── csv/
│   ├── valid/
│   ├── invalid/
│   ├── canonical/
│   └── limits/
└── tsv/
    ├── valid/
    ├── invalid/
    ├── canonical/
    └── limits/
```

The only valid mode directory names are `csv` and `tsv`, and the only valid
category directory names below either mode directory are `valid`, `invalid`,
`canonical`, and `limits`. A native runner MUST reject an extra, missing, or
misnamed mode or category directory, rather than treating it as an empty or
unknown fixture set.

Each case has exactly one direct source file named `<stem>.csv` in
`<mode>/<category>/` when `<mode>` is `csv`, or `<stem>.tsv` when `<mode>` is
`tsv`. The suffix is lowercase and is part of the fixture naming contract. The
source extension MUST match the containing mode directory. The source
extension identifies the source bytes and discovery directory, not necessarily
the effective parse mode. The old trailing `-csv` or `-tsv` fixture-name marker
is not part of the new stem. The stem is the basename without the final
extension and MUST be nonempty. A stem is unique within one mode/category
directory.

Companions use the same stem and mode/category directory:

```text
<mode>/<category>/<stem>.csv  # or .tsv, matching <mode>
<mode>/<category>/<stem>.options
<mode>/<category>/<stem>.expected.values
<mode>/<category>/<stem>.expected.error
<mode>/<category>/<stem>.expected.output
<mode>/<category>/<stem>.limits
```

There is no global manifest. A native runner MUST inspect the direct entries in
each `csv/<category>/` and `tsv/<category>/`, collect only sources whose
extensions match their mode directory, derive companions from each source
stem, and sort relative source paths such as
`csv/valid/<stem>.csv` and `tsv/valid/<stem>.tsv` by bytewise order. Sorting is
not locale order, filesystem enumeration order, case-folded order, or hash
order. Nested directories are not fixture cases in this contract. A source
extension mismatch is a hard fixture-suite failure.

The following are hard fixture-suite failures, not silently skipped cases:

* an extra, missing, or misnamed mode or category directory;
* a source whose extension does not match its containing mode directory;
* a missing required companion;
* an orphan companion with no source of the same stem;
* an unrecognized companion suffix or an inapplicable companion in a category;
* a duplicate source or duplicate stem;
* an invalid source extension or empty stem;
* a duplicate, unknown, or missing key in a structured companion;
* a source that is discovered but not executed exactly once.

The exact companion set is category-specific for both `csv/<category>/` and
`tsv/<category>/`:

| Category directory | Required companions | Inapplicable companions |
|---|---|---|
| `<mode>/valid/` | `.options`, `.expected.values`, `.expected.output` | `.expected.error`, `.limits` |
| `<mode>/invalid/` | `.options`, `.expected.error` | `.expected.values`, `.expected.output`, `.limits` |
| `<mode>/canonical/` | `.options`, `.expected.values`, `.expected.output` | `.expected.error`, `.limits` |
| `<mode>/limits/` | `.options`, `.limits`, `.expected.error` | `.expected.values`, `.expected.output` |

An inapplicable companion is an unrecognized case companion and is a hard
fixture-suite failure.

### 11.2 Companion byte rules

The `.options`, `.expected.values`, `.expected.error`, and `.limits` companions are exact
structured text files. Each MUST:

* be valid UTF-8 scalar bytes;
* contain no leading BOM;
* contain no `CR` byte anywhere;
* use LF, byte `0A`, as the only line ending;
* end with exactly one final LF;
* contain no comments and no blank lines; and
* contain no leading or trailing whitespace on a key/value or semantic record
  outside the JSON payload rules below.

The source `.csv` and `.tsv` files are raw identity bytes and are not subject
to these companion text rules. The `.expected.output` companion is also compared as raw
canonical bytes, not decoded as a display string. A nonempty `.expected.output` MUST
have the canonical no-BOM, LF, and final-LF properties; the empty canonical
output is the zero-byte file.

### 11.3 `.options`

Every case in a `<mode>/<category>/` directory requires one `.options` companion. It consists of exactly four
lines in this order, each appearing exactly once, with no extra keys:

```text
input=bytes|reader|file
mode=csv|tsv|auto
header=present|absent
ragged=error|pad-empty|truncate
```

The vertical bars in the notation mean one selected value, not literal bar
bytes. Keys and values are lowercase ASCII and have no surrounding spaces.
`input`, `mode`, `header`, and `ragged` are the complete required key set.

`mode=auto` is valid only with `input=file`. Byte and reader fixture cases MUST
use a concrete mode matching the source extension and containing mode
directory. For `input=file`, an explicit concrete mode wins over the filename
extension, so a concrete file mode MAY intentionally override that extension
and the runner MUST preserve and execute the override. A file case using
`auto` resolves only `.csv` or `.tsv` and MUST agree with that extension. The
runner rejects a source-extension/mode-directory mismatch, but it MUST NOT
reject a valid explicit concrete file-mode override. An invalid combination is
a hard fixture or API option failure, not an inferred mode.

### 11.4 `.expected.values`

`<mode>/valid/` and `<mode>/canonical/` cases require `.expected.values`. It is the expected
AST-level values companion, containing a sequence of
exactly one record for each path in this order:

1. `/mode`;
2. `/header_present`;
3. `/columns`;
4. `/rows/0`, `/rows/1`, through `/rows/N` in data-row order, with no row
   records when there are no rows; and
5. `/ragged`.

Every line has exactly this shape:

```text
kind<TAB>path<TAB>JSON-payload
```

`kind` is exactly `table`. `<TAB>` is one raw horizontal-tab byte. The path
grammar is fixed:

```text
/mode
/header_present
/columns
/rows/N       where N is a canonical nonnegative decimal index
/ragged
```

`N` has no leading zero except the single digit `0`, and row paths are
contiguous. There are no escaped path characters and no additional paths.

The JSON payloads have these exact decoded shapes:

| Path | JSON value |
|---|---|
| `/mode` | The string `"csv"` or `"tsv"`, equal to the effective mode |
| `/header_present` | JSON `true` or `false`, equal to the effective header state |
| `/columns` | An array of strings. It is the header-name list, or `[]` in header-absent mode |
| `/rows/N` | An array of strings for data row `N`, in column order |
| `/ragged` | An object with exactly `policy`, `synthesized`, and `discarded` |

The `/ragged` object uses the exact member order and shapes below:

```text
{"policy":"error|pad-empty|truncate","synthesized":[],"discarded":[]}
```

The displayed alternatives are notation for one selected policy. The
`synthesized` array contains objects in source encounter order, each with
members in order `row`, `column`, and no other member. A `discarded` array
contains objects in source encounter order, each with members in order `row`,
`column`, `source_field`, and no other member. Every coordinate is a JSON
nonnegative integer with no leading zero. The arrays are empty when no event of
that kind occurred.

The `.expected.values` companion uses compact JSON payloads with no leading or
trailing whitespace. JSON object member order is fixed wherever an object is
specified above. JSON object keys MUST be unique after JSON string decoding;
duplicate keys are a hard companion failure even when a general JSON parser
would keep the last value. Missing or unknown keys are failures for the exact
object shapes above. JSON `null`, numbers outside the coordinate positions,
NaN, infinity, and arbitrary JSON objects or arrays in a scalar position are
not valid payloads.

JSON strings are delimited by `U+0022`. An unescaped string character MUST be a
valid Unicode scalar other than quote, backslash, and C0. The accepted escapes
are `\"`, `\\`, `\/`, `\b`, `\f`, `\n`, `\r`, `\t`, and `\u` followed by
four hexadecimal digits. A `\u` escape for a surrogate is valid only as a
high-surrogate followed immediately by a low-surrogate escape in the same
string, which together decode to one scalar. An isolated surrogate escape is
invalid. Literal and escaped spellings compare after JSON decoding, with no
Unicode normalization. C0 values, including LF and horizontal tab, use JSON
escapes rather than raw control bytes. A JSON payload cannot contain a raw LF,
CR, or separator tab.

JSON decoding is followed by semantic-table validation. Every string in
`/columns` or `/rows/N` MUST be a valid semantic table string for the selected
effective mode. After JSON decoding, it MUST contain no C0 scalar other than
`U+000A` `LF`; `U+0009` horizontal tab is an additional permitted scalar in
TSV and is forbidden in CSV. It MUST contain neither `U+007F` `DEL` nor
`U+000D` `CR`. C1 scalars in `U+0080..U+009F` are permitted in both modes and
MUST NOT be rejected merely because they are C1. An `LF` in a semantic string
MUST be JSON-escaped, using `\n`, `\u000A`, or another spelling permitted by
the JSON rules above. A TSV horizontal tab may use `\t`, `\u0009`, or another
permitted JSON spelling. The JSON `\r` escape remains syntactically valid JSON,
but its decoded `CR` makes the semantic payload invalid, as do the other
decoded forbidden controls.

The companion parser MUST reject a syntactically valid JSON payload whose
decoded strings cannot be produced by a valid source or canonical field in
the selected mode. It MUST also apply the semantic constraints in section 6,
including effective mode agreement, nonempty unique header names, effective
row widths, and the exact ragged metadata. JSON escaping does not make an
otherwise invalid table string representable.

### 11.5 `.expected.error`

`<mode>/invalid/` cases require exactly one `.expected.error` companion. A `<mode>/limits/` case also
requires exactly one `.expected.error` companion. The expected diagnostic companion contains one or more
key/value lines and no prose message:

```text
key=value
```

The first line MUST be exactly one `category=<source-category>` assignment.
For a shared static source fixture, `<source-category>` MUST be exactly one of:

```text
invalid-utf8
invalid-quote
unterminated-quoted-field
invalid-control
invalid-record
invalid-header
duplicate-column
invalid-row-width
resource-limit
```

The API- and companion-layer categories `invalid-mode`, `unexpected-token`,
`io-failure`, `output-failure`, and `unsupported-representation` are not legal
expected categories in a shared source `.expected.error` file. Native/API tests MUST
cover them, including companion-parser failures, outside the shared static
source fixture contract. Keys MUST NOT repeat. The allowed keys for a shared
source `.expected.error` are:

```text
category
byte_offset
byte_length
line
column
record
field
limit
expected_width
actual_width
first_byte_offset
first_byte_length
first_line
first_column
expected
actual
```

The source position group `byte_offset`, `byte_length`, `line`, and `column`
is REQUIRED for `invalid-utf8`, `invalid-quote`,
`unterminated-quoted-field`, `invalid-control`, `invalid-record`,
`invalid-header`, `duplicate-column`, and `invalid-row-width`. For a
`resource-limit` source error, the group is optional when the limit has a
source position and MUST be absent when the limit has none. The shared
`.expected.error` companion pins the choice: a case either includes the complete group
or omits it entirely. If one member is present, all four MUST be
present and occur in that order. `record` MAY follow the position group, and
`field` MAY follow `record`; neither index may appear without the complete
position group, and `field` without `record` is invalid. All are decimal ASCII
integers. Byte offsets, byte lengths, record indexes, and field indexes are
zero-based where zero is permitted. Line and scalar-column values are
one-based. The conventions are those in section 7.2.

Category details are optional unless required by the category:

* `resource-limit` requires `limit=<one exact limit name>`.
* `invalid-row-width` requires `expected_width` and `actual_width`, in that
  order, as nonnegative decimal integers, and requires the complete source
  position group and `record`. When `actual_width` is greater than
  `expected_width`, it also requires `field=<expected_width>` for the first
  extra source field. When `actual_width` is less than `expected_width`,
  `field` MUST be omitted.
* A source `duplicate-column` requires the complete main position group for
  the second occurrence, its `record=0` and `field` index, and the complete
  first-occurrence span group `first_byte_offset`, `first_byte_length`,
  `first_line`, `first_column`, in that order.
* A source `invalid-header` requires the complete main position group,
  `record=0`, and the offending `field` index.
* `expected` and `actual`, when present, MUST occur together and each is one of
  the exact short stable source-token names `delimiter`, `double-quote`, `LF`,
  `CRLF`, `EOF`, `field`, `record`, `valid-utf8-scalar`, or `data`.

A detail key that is not applicable to the category is invalid. The
`expected` and `actual` pair is for source-token details. The `limit`, width,
and first-occurrence details are restricted to the categories specified above.

No `message` key is allowed. The category, positions, indexes, and listed
details are the stable expectation; human-readable diagnostic text is not.
The lines MUST occur in this order: category, complete source position group
when required or present, record and field if present, then category details
in the order listed above. An `.expected.error` file represents exactly one expected
outcome.

### 11.6 `.limits`

Every `<mode>/limits/` case requires exactly one `.limits` companion. It contains one
comment-free assignment and a final LF:

```text
limit-name=positive-finite-decimal
```

`limit-name` MUST be exactly one of the fourteen names in section 8. The value
MUST be a positive finite base-10 integer with no sign, decimal point,
exponent, or leading zero. The initial shared contract uses exactly one
assignment per `.limits` file so that one budget is attributable to one case.
Multiple-budget boundary tests are native/API tests, not a second shared
`.limits` grammar.

A `<mode>/limits/` case is an over-limit rejection and requires `.options`,
`.limits`, and `.expected.error`, with no `.expected.values` or `.expected.output` requirement. Its
`.expected.error` MUST have `category=resource-limit` and a matching `limit=` detail.
Exact-boundary success belongs in `<mode>/valid/` or `<mode>/canonical/` with the ordinary
`.expected.values` and, where encoding is tested, `.expected.output` companions. A native
runner MAY additionally test an exact boundary locally, but it MUST NOT
replace the required over-limit `.expected.error` for a shared limits case. In
particular, an exact-boundary success at a non-default configured limit is
native/API-only: `<mode>/limits/` requires `.expected.error`, while `<mode>/valid/` and `<mode>/canonical/`
reject `.limits` as an inapplicable companion. Shared valid or canonical cases
may exercise the published defaults incidentally, but they cannot request a
non-default limit override.

The operation that charges the named limit is selected by the limit name
itself; no operation or filename key is added to `.options`. A
`max_retained_source_bytes` or `max_syntax_metadata_units` case executes a
lossless parse. A `max_canonical_output_bytes` case parses successfully and
then executes canonical encoding. Every other named limit executes the source
parse. The runner MUST execute the operation charging the named limit, so the
case fails with `resource-limit` for that limit.

### 11.7 `.expected.output`

`<mode>/valid/` and `<mode>/canonical/` cases require `.expected.output`. It contains the exact
raw canonical bytes, including every delimiter, quote, embedded LF, and
final byte. It is not a hex dump, display rendering, or line-ending-tolerant
text comparison. A zero-byte `.expected.output` is valid only for the empty AST-level
table. A nonempty `.expected.output` follows all canonical rules in section 9.

Operation-specific lossless and canonical API behavior is tested by native/API
tests in addition to the source fixture assertions. The shared source naming
contract has only `.csv` and `.tsv` sources, so unknown-extension cases,
reader/file fault injection, output-writer failures, and unsupported
representation cases cannot be expressed as static source fixtures. They MUST
not be approximated by assigning an unrelated source category.

## 12. Conformance and coverage matrix

The matrix below maps the contract to the shared categories and to native/API
coverage. A row marked **both modes** requires sibling CSV and TSV coverage
where the behavior is applicable.

| Requirement | Shared category or companion | Additional native/API coverage | Mode scope |
|---|---|---|---|
| Empty input, BOM-only input, one-field records, multi-field records, final record with or without LF | `<mode>/valid/`, `.expected.values`, `.expected.output` | Empty and BOM identity checks on CST/`SourceTree` values | Both modes |
| Blank physical lines and bare CR outside or inside quotes | `<mode>/invalid/`, `.expected.error` | Position and no-partial-publication assertions | Both modes |
| Valid UTF-8, invalid UTF-8, multibyte scalar positions, leading and later `U+FEFF` | `<mode>/valid/` and `<mode>/invalid/` | Byte, line, and scalar-column assertions | Both modes |
| LF, CRLF, quoted multiline fields, and CRLF semantic LF conversion | `<mode>/valid/`, `<mode>/canonical/`, `.expected.output` | Identity versus canonical comparison | Both modes |
| C0 and DEL rejection, C1 acceptance, CSV tab rejection, TSV tab delimiter and quoted-tab data | `<mode>/invalid/` and applicable `<mode>/valid/` or `<mode>/canonical/` | Exact `invalid-control` category and spans | Both modes |
| Delimiters, quotes, doubled quotes, empty fields, stray quotes, unterminated quotes | `<mode>/valid/`, `<mode>/invalid/`, `<mode>/canonical/` | State-transition and commit assertions | Both modes |
| Explicit header present and absent, empty and duplicate names, exact equality | `<mode>/valid/`, `<mode>/invalid/`, `.expected.values` | Header and indexed lookup assertions | Both modes |
| Header with zero data rows and empty headerless table | `<mode>/valid/`, `.expected.values`, `.expected.output` | Effective header state and column-count assertions | Both modes |
| Rectangular rows, missing cells, extra cells, strict, pad, and truncate policies | `<mode>/valid/`, `<mode>/invalid/`, `.expected.values` | Recovery metadata and source-index assertions | Both modes |
| Canonical quoting, BOM removal, LF output, singleton empty quoting, final LF, empty output | `<mode>/canonical/`, `.expected.output` | Reparse and idempotence assertions | Both modes |
| Exact source identity, including ragged discarded fields | Source file itself in `<mode>/valid/` or `<mode>/canonical/` | Lossless identity operation | Both modes |
| Byte offsets, spans, physical lines, scalar columns, record and field indexes | `<mode>/invalid/` and `<mode>/limits/`, `.expected.error` | Deterministic precedence and bounded diagnostics | Both modes |
| Every named finite input, row, field, cell, source, CST-metadata, diagnostic, and output limit except `max_diagnostics` | `<mode>/limits/`, `.limits`, `.expected.error` | Exact-boundary success and pre-allocation/pre-append/pre-write checks; `max_diagnostics` retention boundaries are native/API-only | Both modes where the limit applies |
| Stable source categories | `<mode>/invalid/` and `<mode>/limits/` | No partial `Table` or `SourceTree` on failure | Both modes |
| `invalid-mode`, `unexpected-token`, `io-failure`, `output-failure`, `unsupported-representation` | Not representable by static source naming alone | Native/API and companion-parser tests | API/companion layer |
| Direct discovery, bytewise sorting, exact companions, orphan and unknown-sidecar failures | `csv/<category>/` and `tsv/<category>/` plus all companions | Native runner discovery tests, including invalid mode directories and source-extension mismatches | Both mode source sets |

Every source-driven row in this matrix requires applicable `.csv` and `.tsv`
sibling coverage under the matching `csv/<category>/` and `tsv/<category>/`
directories. A TSV sibling changes the delimiter and the explicitly
specified horizontal-tab behavior only. It MUST NOT silently acquire a
different header, ragged, UTF-8, line-ending, equality, diagnostic, canonical,
identity, or limit rule.

Static source fixtures cannot directly trigger reader/file faults, output faults,
or unsupported representations. Those cases are part of native/API coverage,
as are unknown filename extensions and API-only mode mismatch tests. The shared
fixtures remain the authority for source grammar, semantic values, canonical
bytes, stable source diagnostics, finite limit outcomes, and paired discovery.

**Last reviewed:** 2026-09-04
