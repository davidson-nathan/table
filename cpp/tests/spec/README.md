# C++ specification runner

The runner reads the shared fixtures under `tests/fixtures/spec/` and checks
the C++ implementation against their expected values, canonical bytes, and diagnostics.
It validates fixture discovery and companion files before executing cases.

Run from the repository root

```sh
make test-spec-cpp
```

See the [format specification](../../../docs/table-format-specification.md#11-conformance-appendix-shared-specification-fixtures) for the fixture contract.
