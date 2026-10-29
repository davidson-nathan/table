# table

`table` is a specification-first, multi-format table library. The initial
format family contains strict CSV and TSV modes. Independent native
implementations are planned for C, C++, Rust, and Go.

## Current status

The repository currently contains the foundation, normative format and fixture
contracts, the complete AST/CST API contract, shared specification and fuzz
inputs, and planning documents. Native parsers, public language API
implementations, and release artifacts are not implemented yet. The root
Makefile deliberately reports missing implementation work rather than treating
an empty language directory as success.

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
c/                         Native C implementation and later C ABI
cpp/                       Independent C++ implementation
rust/                      Independent Rust implementation
go/                        Independent Go implementation and nested module
tests/fixtures/            Shared specification and fuzz data
docs/                      Normative and public documentation
bindings/                  Future ABI-based bindings
dev/                       Plans, blockers, issues, and completed work
```

The normative specification is maintained in the
[format specification](docs/table-format-specification.md). Public behavior is
documented in the [API](docs/table-api.md), [security](docs/table-security.md),
and [release](docs/table-release.md) documents. Shared data will be maintained
under `tests/fixtures/`; native runners remain inside their owning language
tree. No implementation may reuse another implementation's parser or AST/CST
storage.

## Planned commands

```text
make build
make test
make test-spec
make fmt
make vet
make check
```

These commands become executable as the language implementations are added.
Until then, required build and test targets fail with a clear missing-work
message.

## Development workflow

Active plans are under `dev/plans/`, whose single permanent file is the
delivery checklist. Blockers belong in `dev/blockers/`, active issues belong
in the severity directories under `dev/issues/`, and completed work moves to
`dev/archive/`.

Last reviewed: 2026-09-04
