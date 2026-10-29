# Agent Guide for table

This document defines the repository rules for work on `table`.

## First rules

- Read the relevant plan and existing source before editing.
- Match the local organization and keep changes within the owning component.
- Use the root Makefile and the language-specific build tools for verification.
- Do not silently skip a missing implementation, test tree, fixture runner, or
  required verification command.
- Do not install packages, download files, clone repositories, or add
  dependencies without explicit approval.
- Do not read, display, transmit, or log secrets, credentials, tokens, or
  environment-variable values.
- Do not add network, environment, formula, import, interpolation, or code
  execution behavior to the table library.
- Avoid em dashes in documentation. Use commas, colons, or parentheses.

## Project boundaries

The repository contains independent native implementations in `c/`, `cpp/`,
`rust/`, and `go/`. The Go module is nested at `go/go.mod`. Each language owns
its lexer, parser, AST-level semantic table (`Table`), CST/source-preserving
`SourceTree`, encoder, diagnostics, limits, tests, specification runner, and fuzz
harness. Go keeps the public source layout flat in `table.go`/`Table` and
`source_tree.go`/`SourceTree`; only `go/internal/cst` is nested.

Shared material is limited to:

- the written specification under `docs/`;
- source and expected-data files under `tests/fixtures/spec/`;
- raw fuzz inputs under `tests/fixtures/fuzz/`;
- license and release metadata.

No native implementation may import, include, link to, wrap, or generate
parser or AST/CST code from another implementation. The future C ABI is not a
dependency of C++, Rust, or Go.

## Source and test layout

```text
c/                         C source, tests, local runner, fuzz harnesses
cpp/                       C++ source, tests, local runner, fuzz harnesses
rust/                      Rust crate, tests, local runner, fuzz harnesses
go/                        Go module, source tests, local runner, fuzz harnesses
tests/fixtures/spec/       mode-separated valid, invalid, canonical, and limits cases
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
tests/fixtures/fuzz/       lexer, parser, and marshal raw inputs
bindings/                  Future consumers of the stable C ABI
```

Go unit tests stay beside their matching Go source files. Native specification
runners are local to `c/tests/spec/`, `cpp/tests/spec/`, `rust/tests/spec/`, and
`go/tests/spec/`. Native fuzz harnesses are local to `c/fuzz/`, `cpp/fuzz/`,
`rust/fuzz/`, and `go/tests/fuzz/`.

The shared fixture mode directories and category-specific companion rules are
defined by plan 010. Native runners discover `csv/<category>/` and
`tsv/<category>/` directly, reject invalid mode or category directories,
source-extension mismatches, orphan, missing, unknown, and inapplicable
companions, and sort relative fixture paths bytewise. A source under `csv/`
must be `.csv`; a source under `tsv/` must be `.tsv`. The directory identifies
the source extension, not necessarily the effective parse mode: byte and reader
cases use a concrete mode matching that extension, an explicit concrete file
mode may override it, and file auto must match `.csv` or `.tsv`. Do not add
implementation-local files to `tests/fixtures/`. Use `testdata/` inside a
language tree for local-only cases.

## Development workflow

```text
dev/
├── plans/
├── blockers/
├── issues/
│   ├── critical/
│   ├── high/
│   ├── medium/
│   └── low/
└── archive/
    ├── plans/
    └── issues/
        ├── critical/
        ├── high/
        ├── medium/
        └── low/
```

Plans use kebab-case filenames. `dev/plans/checklist.md` is the single
permanent delivery tracker and stays until the final gate closes; every other
plan is transitory and archives when its gate passes. Blockers document
unavailable required prerequisites. Issues document work outside the current
plan. Completed plans and issues move to the matching `dev/archive/`
location.

## Verification policy

The root Makefile orchestrates the independent language commands. It must fail
when a required manifest, source tree, local test, or specification runner is
absent. A command that executes no tests is not a passing verification result.

The initial planned commands are:

```text
make build
make test
make test-spec
make fmt
make vet
make check
```

Missing compilers or other required tools become documented blockers. They are
not solved by adding installation or download steps to the repository.

## Documentation

`docs/table-format-specification.md` is the single authority for CSV and TSV
grammar and format behavior. API, security, and release documents may explain
the contract but must not redefine it. Runnable examples require exact expected
stdout and the specification version. Non-runnable grammar and API sketches
must be marked accordingly.

Last reviewed: 2026-09-04
