# table

`table` is a specification-first, multi-format table library. The initial
format family contains strict CSV and TSV modes. Independent native
implementations are provided for C, C++, Rust, and Go.

## Current status

The repository contains the normative format and fixture contracts, the
AST-level `Table` and CST `SourceTree` API contract, shared specification and
fuzz inputs, and four independent native implementations under `c/`, `cpp/`,
`rust/`, and `go/`. Each implementation owns its lexer, parser, semantic table,
source-preserving tree, encoder, diagnostics, limits, and tests, and each builds
and passes its unit, specification, and fuzz-replay suites.

No release artifacts are published yet. The C ABI and ABI-based bindings are
present in the working tree. The root Makefile orchestrates the language builds and
tests and fails when a required manifest, source tree, test, or specification
runner is absent, so it never reports an empty language tree as success.

## Initial format scope

- CSV uses comma as its delimiter.
- TSV uses horizontal tab as its delimiter.
- Both modes use the same explicit header, ragged-row, quoting, UTF-8,
  diagnostic, and resource-limit model unless their registered delimiter rules
  require a difference.
- Cells are strings. Type conversion is an explicit host operation.
- `ModeAuto` is available only to filename-based APIs and uses `.csv` or
  `.tsv` extensions. Reader and byte APIs require a concrete mode.
- The library does not evaluate formulas, directives, imports, interpolation,
  environment values, or network requests.

## Repository layout

```text
c/                         Native C implementation, including the C ABI
cpp/                       Independent C++ implementation
rust/                      Independent Rust implementation
go/                        Independent Go implementation and nested module
tests/fixtures/            Shared specification and fuzz data
docs/                      Normative and public documentation
bindings/                  ABI-based bindings (Python, JavaScript/TypeScript)
dev/                       Plans, blockers, issues, and completed work
```

The normative specification is maintained in the
[format specification](docs/table-format-specification.md). Public behavior is
documented in the [API](docs/table-api.md), [security](docs/table-security.md),
[release](docs/table-release.md), and [bindings](docs/table-bindings.md)
documents. Shared specification and fuzz
data is maintained under `tests/fixtures/`; native runners remain inside their
owning language tree. No implementation may reuse another implementation's
parser or AST/CST storage.

## Commands

The root Makefile provides these targets:

```text
make build
make test
make test-spec
make fmt
make vet
make check
make ci
```

`make build` builds all four implementations. `make test` runs their unit
suites, `make test-spec` runs their language-local specification runners, and
`make fmt` and `make vet` format and vet the Go implementation. `make check`
runs formatting, vet, and tests together.

`make ci` runs the CI test and binding checks, verifies the packed JavaScript
addon locally, and builds and checks the SDK archive for the current host.
It requires the installed CI toolchains and does not publish packages.
GitHub Actions still runs the full operating system and architecture matrix.

## Development workflow

Active plans are under `dev/plans/`, whose single permanent file is the
delivery checklist. Blockers belong in `dev/blockers/`, active issues belong
in the severity directories under `dev/issues/`, and completed work moves to
`dev/archive/`.

Last reviewed: 2026-12-19
