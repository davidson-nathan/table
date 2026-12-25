# Table Format Specification

**Status:** Normative

This document is the single normative authority for the `table` CSV and TSV
formats. It defines format behavior and the observable boundaries of
`Table` and `SourceTree`. API documentation,
bindings, and native implementations must follow these rules.

The immutable specification versions are:

| Mode | Version | Extension | Delimiter | Quote |
|---|---|---|---|---|
| CSV | `table-csv-1.0` | `.csv` | ASCII comma, `U+002C`, byte `2C` | ASCII double quote, `U+0022`, byte `22` |
| TSV | `table-tsv-1.0` | `.tsv` | horizontal tab, `U+0009`, byte `09` | ASCII double quote, `U+0022`, byte `22` |

An incompatible change requires a new mode specification version. A new
delimiter, extension, or dialect cannot silently change either immutable
version. Grammar notation in this document is non-runnable.

## Contents

- [1. Normative language and terminology](#1-normative-language-and-terminology)
- [2. Mode registry and selection](#2-mode-registry-and-selection)
- [3. Source decoding and character policy](#3-source-decoding-and-character-policy)
- [4. Grammar](#4-grammar)
- [5. Deterministic byte and state transitions](#5-deterministic-byte-and-state-transitions)
- [6. AST-level semantic table](#6-ast-level-semantic-table)
- [7. Diagnostics](#7-diagnostics)
- [8. Finite limits](#8-finite-limits)
- [9. Canonical encoding](#9-canonical-encoding)
- [10. CST, lossless parsing, and identity](#10-cst-lossless-parsing-and-identity)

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
* **Physical line** is the source segment between line endings or between a
  line ending and the end of source. Line endings inside quoted fields also
  advance the physical line number.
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
   occurs before source parsing.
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
combination with this category. `unexpected-token` is reserved for an
unexpected token in an API representation whose own grammar is being parsed. It is not a catch-all source syntax category. In particular,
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
and `.tsv` source bytes cannot directly trigger them.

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

`max_syntax_metadata_units` counts CST metadata and does not count AST-level
cells or strings.

Source parsing stops at the first error and retains at most one diagnostic.

Finite defaults are API-owned. This specification defines limit names, units,
and accounting. The [API contract](table-api.md#limits-and-defaults) publishes
the exact finite defaults. Every public operation then supplies the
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

Identity rendering MUST preserve the source bytes without canonicalizing them. A failed parse publishes no CST/`SourceTree` and no
partially accepted identity.
