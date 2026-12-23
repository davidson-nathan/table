# table bindings

Secondary-language bindings consume only the stable public C ABI. They do not
share parser code with the native implementations or define a competing CSV/TSV
grammar.

## ABI boundary

- ABI version token: `1.0` (`TABLE_ABI_VERSION_MAJOR` and
  `TABLE_ABI_VERSION_MINOR`).
- Public header: `c/include/table_abi.h`.
- CTest: `table_c_abi`.

A binding includes this header, links only the `table_abi` library, and calls
only documented ABI functions. It owns its conversion, error, lifetime, thread,
and package-test layers. It does not copy parser code, redefine the grammar, or
validate another native implementation. C++, Rust, and Go do not consume the
ABI. JavaScript and TypeScript share one npm package, `@nathansan/table`.

## Conversion and ownership contract

Every binding maps the C ABI to host types without changing observable
behavior. `c/include/table_abi.h` remains the authority for constants and
signatures.

### Bytes

`TableString`, `TableBytes`, source spans, and source identity cross the
boundary as length-aware byte sequences: `bytes` in Python, and `Uint8Array`
in JavaScript and TypeScript. Nothing is treated as a NUL-terminated string,
and embedded NUL bytes survive round trips. There is no implicit UTF-8 decode.
Text accessors decode explicitly and raise on malformed UTF-8; malformed input
stays representable as bytes.

### 64-bit

`size_t`, `uint64_t`, and `int64_t` map to Python `int` and JavaScript
`BigInt` (typed as `bigint` in TypeScript). A convenience accessor that returns
a host `number` range-checks the value and throws when it is not exactly
representable. No 64-bit value is silently rounded through a double.

### Ownership

Every handle created by the ABI is owned by exactly one host wrapper. A
wrapper refuses further use after it is closed. Where the host language offers
deterministic disposal, close is idempotent and is the primary release path.
Finalizers are a last-resort safety net only, never the primary path.

The borrowed `Table` view of a `SourceTree` is a host wrapper that keeps the
owning `SourceTree` alive for as long as the view exists. ABI-borrowed pointers
are copied into host-owned values before the owning `Table` or `SourceTree` can
change or be destroyed.

### Errors

Every non-OK status maps to a host exception carrying the status name, the
category name, the message, and any available position, record, field, limit,
widths, first occurrence, expected, or actual values. A status-only failure
still produces an exception with the status and category names.

`TABLE_STATUS_EOF` is not an error: it maps to iterator completion.

### Threading

Native handles are not thread-safe. One handle is used by one thread at a time,
or by callers that provide their own external synchronization. The Python
binding releases the GIL only around ABI calls that touch no Python object, and
keeps every borrowed buffer owned by the Python side for the whole call. The
Node addon is synchronous and keeps no global mutable state.

### Options

The full `TableOptions` is settable from each host language, including
delimiter and mode selection, header handling, and ragged-row policy. Fields
left unset keep the ABI defaults.

### Limits

All 14 `TableLimits` fields are settable from each host language. An explicit
zero keeps the ABI's zero semantics for that field, including "unlimited" where
the ABI defines it, and is distinct from leaving the field at its default.
Values pass as 64-bit integers without truncation. JavaScript and TypeScript
import the same package root and use the same runtime implementation.

Last reviewed: 2026-12-19
