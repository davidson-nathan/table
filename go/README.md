# table Go implementation

This directory will own the independent Go implementation and its nested Go
module. The root repository has no Go module. Go source, matching unit tests,
the local specification runner, and fuzz harnesses remain under this directory.

The package is flat for the lexer, parser, and public API, with only
`internal/cst` nested. The semantic representation is the immutable AST-level
table, publicly exposed as `Table`, and the concrete syntax tree (CST) is
publicly exposed as `SourceTree`. They are defined in `table.go` and
`source_tree.go` beside their matching tests.

```text
go/
├── go.mod
├── doc.go
├── options.go
├── limits.go
├── errors.go
├── lexer.go
├── parser.go
├── decoder.go
├── marshal.go
├── values.go
├── table.go
├── source_tree.go
├── *_test.go
├── tests/
│   ├── spec/
│   │   └── spec_test.go
│   └── fuzz/
│       └── fuzz_test.go
└── internal/
    └── cst/
        ├── kind.go
        ├── node.go
        └── tree.go
```

The file list above is the planned plan 034 ownership layout. Plan 020 fixes
the public `Table` and `SourceTree` names, the flat public package, and the
`internal/cst` nesting; additional private decomposition remains owned by plan
034. The module and parser source are added by the native implementation plan.
No Go implementation exists yet. `internal/cst` remains an implementation
detail; it is not a second public package or a shared implementation with
another language.

Last reviewed: 2026-09-04
