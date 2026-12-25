# Shared test fixtures

The specification corpus lives in `spec/{csv,tsv}/{valid,canonical,invalid,limits}/`.
Each source file has a matching stem for its companion files. The runners
validate the directory layout and companion files before executing cases.

| Companion | Used by | Purpose |
|---|---|---|
| `.options` | All cases | Input mode, header handling, and other parse options |
| `.expected.values` | Valid and canonical | Ordered semantic table fields |
| `.expected.output` | Valid and canonical | Exact canonical output bytes |
| `.expected.error` | Invalid and limits | Stable diagnostic fields |
| `.limits` | Limits | Resource budget overrides |

Keep source and output bytes intact, including BOMs and line endings. See the
[format specification](../../docs/table-format-specification.md) for the
semantic fields, diagnostics, and limits.

## Run the specification corpus

From the repository root, run `make test-spec` for all language runners or
use `make test-spec-c`, `make test-spec-cpp`, `make test-spec-go`, and
`make test-spec-rust` individually. The C CMake test target also accepts a
fixture root argument for focused runner validation.

The `fuzz/` directories contain separate fuzzing corpora.
