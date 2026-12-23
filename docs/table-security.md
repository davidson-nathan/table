# Table Security

**Status:** Source-grounded security contract.

This document explains the security and ownership boundary of the initial
`table` release. It does not define format behavior.
[`docs/table-format-specification.md`](table-format-specification.md) is the
sole normative authority for CSV and TSV grammar, diagnostics, limits,
canonical encoding, and identity. The public contract is
[`docs/table-api.md`](table-api.md). This document cites both and records which
guarantees are implemented in `c/`, `cpp/`, `rust/`, and `go/`.

The immutable specification versions are `table-csv-1.0` for CSV and
`table-tsv-1.0` for TSV. Both modes share one grammar except for the registered
delimiter and the TSV horizontal-tab rule.

## Untrusted input model

Every source is untrusted bytes. The parser treats a byte slice, a bounded
reader, and a file read through a filename API identically: it consumes raw
bytes, performs leading-BOM handling, decodes UTF-8 scalars, and applies the
normative transition machine before any AST-level `Table` or CST/`SourceTree`
is published.

The parser does not trust:

- the UTF-8 validity, length, or scalar boundaries of the input;
- quote placement, delimiter placement, line-ending spelling, or record
  termination;
- header uniqueness or header-name nonemptiness;
- row width, field count, cell size, or total size;
- a reader that reports an error, short read, or end of input;
- a filename extension to describe the file contents;
- any cell content as a type, formula, directive, or instruction.

`ModeAuto` is a filename convenience, not trust in the file contents. The
effective mode stored in a published value is always `csv` or `tsv`, never
`auto`.

## No ambient capability

Table data has no network, environment, filesystem directive, formula,
import, interpolation, or code execution behavior. This is a format rule and
an API rule, not a policy that an implementation may relax.

- **Network:** no public header exposes a network operation, and the format has
  no network lookup.
- **Environment:** no public API reads environment variables, and the format
  has no environment lookup.
- **Filesystem directive:** table data has no directive syntax. The only
  filesystem access is the explicit, caller-named file entry point
  (`ParseFile` and `ParseFileLossless` in the public APIs, `table_parse_file`
  and `table_parse_file_lossless` in C). A path is opened because the caller
  passed it, never because a cell requested it.
- **Formula:** a cell is a string. Values such as `30`, `true`, and the empty
  string are not converted to numbers, booleans, or null, and nothing is
  evaluated.
- **Import and interpolation:** the format has no import syntax and no
  interpolation. A backslash has no quoting meaning.
- **Code execution:** no cell is compiled, interpreted, reflected over, or
  executed. `Unmarshal` is a byte-to-`Table` operation, not a host-value
  decoder.

The same rule excludes comments, comment markers, escape sequences, type
inference, schema inference, and null-marker conventions. The parser also
performs no Unicode normalization, case folding, locale conversion, trimming,
or whitespace folding.

## Finite limits

Every parse, lossless parse, canonical encode, reader operation, and host
projection has finite budgets. The specification's section 8 defines the
stable names, units, and charge points. The published defaults are owned by
[`docs/table-api.md`](table-api.md) and are identical in the four
implementations.

| Limit | Published default | Bounds |
|---|---:|---|
| `max_input_bytes` | `16777216` | Raw source bytes consumed, including a leading BOM |
| `max_records` | `1000000` | Source records committed, including a header record |
| `max_data_rows` | `1000000` | Semantic data rows, excluding a header |
| `max_fields_per_record` | `16384` | Source fields in one record |
| `max_total_fields` | `16777216` | Source fields committed across the operation |
| `max_columns` | `16384` | Effective semantic column count |
| `max_header_bytes` | `1048576` | Raw bytes of the header record |
| `max_cell_bytes` | `1048576` | Decoded bytes in one field value |
| `max_total_cell_bytes` | `67108864` | Sum of decoded field-value bytes |
| `max_retained_source_bytes` | `16777216` | Source bytes retained by a `SourceTree` |
| `max_syntax_metadata_units` | `16777216` | Retained CST metadata entries |
| `max_diagnostics` | `1` | Retained structured diagnostics per operation |
| `max_diagnostic_bytes` | `65536` | UTF-8 bytes of retained diagnostic fields |
| `max_canonical_output_bytes` | `67108864` | Canonical output bytes |

Zero or absent never means unlimited. Each limit field is normalized
independently: zero selects the published finite default, a positive finite
value is used as configured, and a negative value is rejected before source
parsing. `Limits{}` and `Options{}` therefore use the same finite defaults as
`DefaultLimits()` and `DefaultOptions()`. This normalization is implemented in
`go/limits.go` (`normalizeLimits`), `rust/src/lib.rs` (`Limits::normalized`),
`c/src/table_alloc.c` (`table_normalize_limits`), and
`cpp/src/table.cpp` (`normalize_limits`).

Limits are checked before allocation, pre-allocation, append, row or field
publication, source retention, metadata retention, diagnostic retention, and
output write. A limit failure reports `resource-limit` with the exact stable
limit key. A bounded reader stops before consuming a byte that would exceed
`max_input_bytes`. Ragged recovery and canonical quoting do not amplify work:
discarded fields are decoded and charged before they are discarded, and
canonical output is counted before a buffer is allocated.

`max_diagnostics` and `max_diagnostic_bytes` are themselves bounded. When
retaining a diagnostic would exceed either budget, the operation reports
`resource-limit` for the exhausted diagnostic budget, replacing the underlying
error; that replacement diagnostic is exempt from both budgets.

## Checked arithmetic and validation before indexing

All count, byte, span, multiplication, and addition arithmetic must be checked
for overflow. The requirement is normative in the specification's section 8.
The implementations use checked size helpers or checked operations at
untrusted-input-reachable sites:

- C: `table_size_add` and `table_size_mul` validate before allocation in
  `c/src/table_alloc.c`.
- C++: `checked_add` and `checked_add_u64` guard buffer growth, offsets,
  metadata counts, and byte totals in `cpp/src/table.cpp`.
- Rust: `checked_add` and `checked_sub` guard lexer and parser offsets, counts,
  spans, and sizes in `rust/src/lexer.rs` and `rust/src/parser.rs`.
- Go: retained bytes are grown only after an explicit overflow guard
  (`appendWithinLimit` in `go/parser.go`), and counts are compared against the
  normalized `int64` budgets before conversion or allocation.

Validation precedes index use. UTF-8 scalar decoding happens before ordinary
data classification; structural quote, delimiter, and line-ending transitions
happen before generic control classification; and a cell or metadata limit is
checked before the corresponding append or retention. Errors use the
authoritative zero-based `byte_offset` for slicing and limit accounting, and a
record or field index is reported only when the specification requires it.

An implementation's observable behavior is the specification's deterministic
error precedence, not a private order. The specification's section 5.4 fixes
that precedence, including that API and mode validation precede source
parsing, that a reader failure is `io-failure`, and that a row-width mismatch
is detected before the next source byte is read.

## Diagnostic content

Diagnostics carry stable structured fields: a category from the fixed
fourteen-name set, an optional complete source position group
(`byte_offset`, `byte_length`, `line`, `column`), optional zero-based source
`record` and `field` indexes, the exact limit key for `resource-limit`, widths
for `invalid-row-width`, the first occurrence for `duplicate-column`, and
bounded expected/actual details where the specification defines them.

Diagnostic text, if a language API exposes it, is bounded contextual text and
is not a stable fixture field. It must not contain complete source data,
environment data, or secrets. The `Error()` string in Go and the display text
in Rust and C++ are therefore informative only; callers that need stable data
use the structured accessors.

Positions are counted in Unicode scalar values for columns and in physical
lines for line numbers. A leading BOM is counted for source accounting and
absent from cell values. A malformed UTF-8 report points at the first byte that
cannot participate in a valid scalar.

## File-mode resolution without content sniffing

A concrete mode is always known before lexical parsing begins. The extension
registry is separate from the grammar:

- `ModeAuto` is accepted only by a filename API. Byte and reader APIs reject it
  before parsing because they have no filename.
- With `ModeAuto`, a `.csv` or `.tsv` extension is resolved case-insensitively
  before the file is opened. An unknown extension is `invalid-mode`.
- An explicitly selected concrete mode wins over the extension and accepts the
  caller's path unchanged.
- No API selects a mode by inspecting the first delimiter or any other source
  bytes.
- The reader and file entry points report an open, read, or close failure as
  `io-failure`; the failure is never converted into a source syntax error.

This is implemented by `resolveFileMode` in `go/options.go`, by
`validate_file_options` in `rust/src/lib.rs`, by `resolve_file_mode` in
`c/src/table.c`, and by the file-mode resolution in `cpp/src/table.cpp`.

## Ownership and lifetimes

A successful operation publishes a fully validated, immutable value. Source
bytes given to a parse call are borrowed for the duration of that call, and
the caller must not mutate them while the call is still reading. Lossless
parsing retains its own copy of the source, so mutating the caller's input
after return cannot change identity output.

`Table` owns semantic strings and rows. `SourceTree` owns source identity and
the CST-to-source mapping, and exposes an AST-level `Table` view. Identity
bytes and canonical bytes are separate results: canonical encoding never uses
identity bytes as a shortcut, and identity rendering never canonicalizes the
source.

| Language | `Table` | `SourceTree` and identity | Borrowed views |
|---|---|---|---|
| C | `table_init` before use; `table_destroy` releases it; strings returned by `table_cell` and `table_column_name` are borrowed until the owning table is destroyed or replaced | `table_source_tree_init`/`table_source_tree_destroy`; the tree owns a copy of the source; `table_source_identity_copy` returns an owned `TableBytes` released with `table_bytes_destroy` | `table_source_tree_table` is borrowed for the lifetime of its tree |
| C++ | Value type with copy and move, destroyed by RAII | `SourceTree` owns `source_`; `identity_bytes()` returns an owned `std::string` copy | `SourceTree::table()` returns a `const Table*` valid while the tree is alive and not moved |
| Rust | `Table` owns its strings and rows; accessors return references tied to the table | `SourceTree` owns `Vec<u8>` source; `identity_bytes()` returns `&[u8]` borrowed from the tree | `SourceTree::table()` returns `&Table` |
| Go | Accessors return defensive copies of columns, rows, and ragged metadata; strings are immutable | `SourceTree` retains copied source; `IdentityBytes()` returns a defensive copy | `SourceTree.Table()` returns a cloned `*Table`, not retained storage |

Caller-retained identity rules:

- The source file itself is the only external identity value. There is no
  identity sidecar.
- A caller that keeps identity bytes beyond the lifetime of a Rust
  `SourceTree` must copy the borrowed slice. C, C++, and Go return owned
  results from their identity accessors, and C and Go require the documented
  destroy or copy discipline.
- Mutating a slice returned by `IdentityBytes` in Go cannot mutate the tree,
  and mutating the caller's original input cannot change retained identity.
  The Go ownership tests exercise both properties
  (`go/ownership_test.go`).
- Canonical bytes returned by an encoder are fresh output and are never an
  alias of caller option storage.

After publication, the Go contract supports concurrent read-only calls on one `Table`
or `SourceTree`, as well as independent parse operations. Concurrent mutation
of caller input during an active parse, or of application-owned option storage
before a call completes, is outside the contract. The C, C++, and Rust headers
do not declare a broader concurrency guarantee.

## Failure atomicity

A failed parse publishes neither a partial `Table` nor a partial
`SourceTree`, even when source-field accounting has already occurred. A failed
canonical encode returns no canonical result, and a failed `Unmarshal` leaves
its destination unchanged as observable through the public API.

- C: parsing builds temporary table and tree values and replaces the
  destination only on success. The header states that parse destinations must
  be initialized and that failures leave them unchanged.
- C++: `Parse` and `ParseLossless` return `Result<T>` with no value on failure;
  `Unmarshal` assigns the destination only after a successful parse.
- Rust: parse and encode return `Result`; `unmarshal` assigns the destination
  only after `parse` succeeds.
- Go: `Parse` returns `nil` on error; `Unmarshal` parses into a temporary table
  and assigns only on success.

For `RaggedError`, a row-width failure publishes no table. For
`RaggedPadEmpty` and `RaggedTruncate`, recovery metadata describes the accepted
source operation in the published table; canonical bytes contain only the
resulting semantic rows. A `SourceTree` retains discarded source fields as
identity bytes even when the AST view truncated them.

The initial byte-returning marshal APIs are all-or-nothing. `output-failure`
is reserved for a future writer API that may have received a partial prefix;
no writer API exists in the initial contract.

## Verification tooling

The repository's security evidence is per language. The commands below are
recorded by the verification and security contract; none of them is replaced by
agreement between implementations.

| Language | Checks | Command or tool |
|---|---|---|
| C | Address and undefined-behavior sanitizers | CMake build with `-fsanitize=address,undefined -fno-omit-frame-pointer` under `/tmp/opencode/table-c-asan`, then `ctest` |
| C | Leak check | `ctest --test-dir c/build --output-on-failure -T memcheck` when valgrind is installed |
| C | Allocation-failure injection | `TABLE_ENABLE_TEST_HOOKS` hooks in `c/src/table_alloc.c` |
| C | Fuzz seed replay | CTest targets `table_c_fuzz_{lexer,parser,marshal}` |
| C++ | Address and undefined-behavior sanitizers | The same CMake build with `CMAKE_CXX_FLAGS` under `/tmp/opencode/table-cpp-asan` |
| C++ | Leak check | `ctest --test-dir cpp/build --output-on-failure -T memcheck` when valgrind is installed |
| C++ | Fuzz seed replay | CTest targets `table_cpp_fuzz_{lexer,parser,marshal}` |
| Rust | Unit, specification, and fuzz replay tests | `cargo test --manifest-path rust/Cargo.toml` |
| Rust | Unsafe code | None required: `rg unsafe rust/src` returns no matches and the crate contains no unsafe code, so no unsafe invariant is required. Miri is not part of the repository toolchain |
| Go | Race detector | `go -C go test -race -count=1 ./...` through `make test-go` |
| Go | Fuzz seed replay and ownership | `go test ./...` includes `go/tests/fuzz`; `go/ownership_test.go` covers defensive copies and identity isolation |

A required check that cannot run is a blocker under `dev/blockers/`, never a
silent pass and never a skipped line. This includes a platform without race
detector support, a missing valgrind, and Miri if it becomes required. The Go
release contract already requires a toolchain and platform that support the
race detector.

## Non-runnable examples

These sketches show the security-relevant API shape. They are non-runnable:
the repository has no command-line executable, and each example requires a
language build. No expected stdout is claimed.

```go
// Non-runnable sketch. Requires the go/ module build.
opts := table.DefaultOptions()
opts.Limits.MaxInputBytes = 0 // selects the finite default, never "unlimited"
```

```c
/* Non-runnable sketch. Requires the C11 build. */
Table table;
TableError error;
table_init(&table);
TableStatus status = table_parse(source, length, NULL, &table, &error);
if (status != TABLE_STATUS_OK) {
  /* The destination is unchanged: no partial table was published. */
}
table_destroy(&table);
```

```rust
// Non-runnable sketch. Requires the Rust crate build.
let tree = table::parse_lossless(source, table::Options::default())?;
let identity: &[u8] = tree.identity_bytes(); // borrowed from the tree
let semantic: &table::Table = tree.table();
```

```cpp
// Non-runnable sketch. Requires the C++17 build.
table::Result<table::SourceTree> tree = table::ParseLossless(source);
const table::Table* view = tree.value()->table(); // valid while tree lives and is unmoved
```

A runnable example would additionally have to record its exact command, exact
stdout, and the applicable `table-csv-1.0` or `table-tsv-1.0` specification
version. None is provided here because these examples cannot be executed
without a build.

Last reviewed: 2026-12-19
