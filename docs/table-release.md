# Table Release

**Status:** Release record, incomplete. Gate 5 is open.

This document is the Gate 5 release record required by plan 050. It records
one complete version tuple, the platform and command floors, package
integrity metadata, the 4x4 canonical producer/consumer matrix, the
documentation example results, and the rollback tuple selection. Every entry
either has a recorded value or is marked `pending` with the exact command that
will fill it. No value is estimated or invented.

Gate status is tracked only in `dev/plans/checklist.md`; this record does not
duplicate it. The normative format authority is
[`docs/table-format-specification.md`](table-format-specification.md). The
public contract is [`docs/table-api.md`](table-api.md).

## Version tuple

```text
table library version: 0.1.0
CSV specification version: table-csv-1.0
TSV specification version: table-tsv-1.0
shared specification-fixture version: table-fixtures-1.0
C ABI version: 1.0
C implementation revision: 8dc87ed
C++ implementation revision: 76e6051
Rust implementation revision: 4458836
Go implementation revision: 4458836
documentation revision: 7133a47
```

| Tuple entry | Value or state | Source | Fill command |
|---|---|---|---|
| table library version | `0.1.0` | `VERSION 0.1.0` in `c/CMakeLists.txt` and `cpp/CMakeLists.txt`, `version = "0.1.0"` in `rust/Cargo.toml`; `go/go.mod` declares no version. Plan 050 keeps CSV and TSV at alpha `v0.x.x` until Gates 4 through 6 pass. | None; recorded from the manifests. |
| CSV specification version | `table-csv-1.0` | Version table in `docs/table-format-specification.md`. | `rg -n 'table-csv-1\.0' docs/table-format-specification.md` |
| TSV specification version | `table-tsv-1.0` | Version table in `docs/table-format-specification.md`. | `rg -n 'table-tsv-1\.0' docs/table-format-specification.md` |
| shared specification-fixture version | `table-fixtures-1.0` | This release's fixture-set version: the first frozen fixture set matching the 1.0 CSV and TSV specifications. | None; assigned by this release record. |
| C ABI version | `1.0` | `TABLE_ABI_VERSION_MAJOR 1` and `TABLE_ABI_VERSION_MINOR 0` in `c/include/table_abi.h`. | `rg -n 'TABLE_ABI_VERSION_(MAJOR|MINOR)' c/include/table_abi.h` |
| C implementation revision | `8dc87ed` | Repository history. | `git log -1 --format=%H -- c/` |
| C++ implementation revision | `76e6051` | Repository history. | `git log -1 --format=%H -- cpp/` |
| Rust implementation revision | `4458836` | Repository history. | `git log -1 --format=%H -- rust/` |
| Go implementation revision | `4458836` | Repository history. | `git log -1 --format=%H -- go/` |
| documentation revision | `7133a47` | Repository history. | `git log -1 --format=%H -- docs/` |

Revisions are abbreviated commit IDs recorded 2026-12-19. Repository HEAD is
`445883642d40`. The working tree has uncommitted changes from the current gate
work, so these revisions do not include those pending changes.

Every tuple entry is recorded above.

## Platform and command floors

Only floors declared or required by the repository are listed. No minimum
operating system version is declared.

| Component | Floor | Source |
|---|---|---|
| CMake | 3.16 | `cmake_minimum_required(VERSION 3.16)` in `c/CMakeLists.txt` and `cpp/CMakeLists.txt` |
| C compiler | C11 | `CMAKE_C_STANDARD 11` in `c/CMakeLists.txt` |
| C++ compiler | C++17 | `CMAKE_CXX_STANDARD 17` in `cpp/CMakeLists.txt` |
| Rust | edition 2021 | `edition = "2021"` in `rust/Cargo.toml` |
| Go | 1.22 | `go 1.22` in `go/go.mod` |
| Shell | POSIX shell utilities used by the root Makefile: `find`, `printf`, `rm` | `Makefile` |
| Test driver | `ctest`, shipped with CMake | `Makefile` |
| Checksum | `sha256sum`, or `shasum -a 256` on macOS | Plan 050 packaging commands |
| Git | any client able to read repository history | Revision tuple entries |

The Go test target runs `go test -race`, so the Go toolchain and platform must
support the race detector. The root Makefile uses `cmake`, `ctest`, `cargo`,
`go`, and `make` directly; it declares no additional command version.

## Packages and checksums

Each implementation is an independently buildable package from its own
directory: Go from `go/`, C from `c/`, C++ from `cpp/`, and Rust from `rust/`.
Release builds succeeded from the repository root on 2026-12-19. Go is
source-distributed with no binary artifact, verified by build only.

| Package | Build and test commands | Artifact | SHA-256 |
|---|---|---|---|
| Go | `go -C go build ./...` and `go -C go test -race -count=1 ./...` | none; source-distributed | not applicable |
| C | `cmake -S c -B c/build-release -DCMAKE_BUILD_TYPE=Release && cmake --build c/build-release` | `c/build-release/libtable_c.a` | `440e8924dbdec20586e9b4533a68328c557d12786fef2be58def93e43cd81fec` |
| C | same | `c/include/table.h` | `9a410e0a8ae95f6bc80ef2f3c42ca3a0ab853860bedba01f8bc576ea9ff6d84f` |
| C++ | `cmake -S cpp -B cpp/build-release -DCMAKE_BUILD_TYPE=Release && cmake --build cpp/build-release` | `cpp/build-release/libtable_cpp.a` | `c9471d3a985be7f35871a137787b395616d185cab659004d91f11552ec8c4c55` |
| C++ | same | `cpp/include/table/table.hpp` | `8b2774d9a07fbdf909909d17431d240fc7b3a9ae1272214bd61cd3ebf32dde52` |
| Rust | `cargo build --release --offline --manifest-path rust/Cargo.toml` | `rust/target/release/libtable.rlib` | `0cc6d1da3e1690c219809638b86a0adeafba1047421a11729d07a37b87465f0d` |

Aggregate verification runs `make build`, `make test`, `make test-spec`, and
`make check`, with `git status --porcelain` empty afterwards so formatting
changed nothing. On macOS, replace `sha256sum <artifact>` with
`shasum -a 256 <artifact>`.

## 4x4 canonical producer/consumer matrix

The matrix consumes the cross-language evidence recorded by plan 040. For
every `canonical/` fixture, all four implementations act as both producers and
consumers, using the `.expected.values` and `.expected.output` companions as
the complete matrix input.

Each of the 16 cells covers all 22 canonical fixtures, 11 CSV and 11 TSV.
Producers were already verified to emit exactly `.expected.output` (Gate 4
evidence). The consumer check runs inside each consuming language's
specification runner: the runner parses every canonical fixture's
`.expected.output` with the same effective options, matches mode, header state,
columns, rows, and cells, requires empty ragged recovery, and re-encodes through
its own encoder byte-identically. Diagonal cells do not substitute for
cross-language cells. Identity is compared separately against the original
source per implementation; there is no identity sidecar.

The producer command is the producing language's specification runner. The
consumer command is the same runner for the consuming language, because the
consumer check is part of that runner's canonical fixture loop. Every command
runs from the repository root. The canonical bytes checksum is the
`.expected.output` SHA-256 manifest below.

| Producer | Consumer | Fixture | Canonical bytes SHA-256 | Producer command | Consumer command | Result |
|---|---|---|---|---|---|---|
| C | C | all 22 canonical fixtures | manifest below | `make test-spec-c` | `make test-spec-c` | pass (2026-12-19, `make test-spec`) |
| C | C++ | all 22 canonical fixtures | manifest below | `make test-spec-c` | `make test-spec-cpp` | pass (2026-12-19, `make test-spec`) |
| C | Rust | all 22 canonical fixtures | manifest below | `make test-spec-c` | `make test-spec-rust` | pass (2026-12-19, `make test-spec`) |
| C | Go | all 22 canonical fixtures | manifest below | `make test-spec-c` | `make test-spec-go` | pass (2026-12-19, `make test-spec`) |
| C++ | C | all 22 canonical fixtures | manifest below | `make test-spec-cpp` | `make test-spec-c` | pass (2026-12-19, `make test-spec`) |
| C++ | C++ | all 22 canonical fixtures | manifest below | `make test-spec-cpp` | `make test-spec-cpp` | pass (2026-12-19, `make test-spec`) |
| C++ | Rust | all 22 canonical fixtures | manifest below | `make test-spec-cpp` | `make test-spec-rust` | pass (2026-12-19, `make test-spec`) |
| C++ | Go | all 22 canonical fixtures | manifest below | `make test-spec-cpp` | `make test-spec-go` | pass (2026-12-19, `make test-spec`) |
| Rust | C | all 22 canonical fixtures | manifest below | `make test-spec-rust` | `make test-spec-c` | pass (2026-12-19, `make test-spec`) |
| Rust | C++ | all 22 canonical fixtures | manifest below | `make test-spec-rust` | `make test-spec-cpp` | pass (2026-12-19, `make test-spec`) |
| Rust | Rust | all 22 canonical fixtures | manifest below | `make test-spec-rust` | `make test-spec-rust` | pass (2026-12-19, `make test-spec`) |
| Rust | Go | all 22 canonical fixtures | manifest below | `make test-spec-rust` | `make test-spec-go` | pass (2026-12-19, `make test-spec`) |
| Go | C | all 22 canonical fixtures | manifest below | `make test-spec-go` | `make test-spec-c` | pass (2026-12-19, `make test-spec`) |
| Go | C++ | all 22 canonical fixtures | manifest below | `make test-spec-go` | `make test-spec-cpp` | pass (2026-12-19, `make test-spec`) |
| Go | Rust | all 22 canonical fixtures | manifest below | `make test-spec-go` | `make test-spec-rust` | pass (2026-12-19, `make test-spec`) |
| Go | Go | all 22 canonical fixtures | manifest below | `make test-spec-go` | `make test-spec-go` | pass (2026-12-19, `make test-spec`) |

Aggregate result: `make test-spec` passed on 2026-12-19 (Go specification
runner ok, C CTest spec 1/1, C++ CTest spec 1/1, Rust spec 4/4).

### Canonical bytes checksum manifest

`sha256sum` of each canonical `.expected.output`:

```text
tests/fixtures/spec/csv/canonical/bom-crlf-eof.expected.output  5b8e2ce1f3f6aa47d1c6da0ab49298890f12338f5244ec4e8e7ec1ee069d7f68
tests/fixtures/spec/csv/canonical/bom-only.expected.output  e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
tests/fixtures/spec/csv/canonical/empty-document.expected.output  e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
tests/fixtures/spec/csv/canonical/header-only.expected.output  357101892351a6bfbd7d72dd538768f37e76e1a1bb052b9b76ae07fc9ea39ce5
tests/fixtures/spec/csv/canonical/leading-feff.expected.output  1b3e2b546ba65adee1ac85ddbab83633294ce7aa8a90bf55d6d1a873364fccd2
tests/fixtures/spec/csv/canonical/mode-delimiters.expected.output  51ef78dc8ab0fd84bc5550ed47147f33fd4fd4e6e96c1d420b160888fbe46104
tests/fixtures/spec/csv/canonical/multi-empty-fields.expected.output  79cd665b58a7c1b74be7fa6986d4479003facfebf83d6e9f932219dc06cab8b2
tests/fixtures/spec/csv/canonical/pad-empty.expected.output  f429359e7632a7003d3fd178dde350d2d31fc8d2c8dd3080ac5bd4501e6eaf5f
tests/fixtures/spec/csv/canonical/quote-normalization.expected.output  e19977397470ac6ac096db8504099d4c2fe44740626d983d404ee553d5bfc125
tests/fixtures/spec/csv/canonical/singleton-empty.expected.output  bd85bcdb8d4e613a79cb62d0903946ad10c83e63dc75f67614c159c0dbf4d184
tests/fixtures/spec/csv/canonical/truncate-extra.expected.output  83f1762b3811b9c6c3f3ec4b066a31308be68ae3d3573048910f0c88fce64c62
tests/fixtures/spec/tsv/canonical/bom-crlf-eof.expected.output  f0f9556e97511b47c7d04cb0b13fdf68806201a5a165a4d2bfcb604b5f48acac
tests/fixtures/spec/tsv/canonical/bom-only.expected.output  e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
tests/fixtures/spec/tsv/canonical/empty-document.expected.output  e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
tests/fixtures/spec/tsv/canonical/header-only.expected.output  161815a46b2f6bce0f45c3e96624f8cf1d949f70e93c1187e5161c975aa5b4f7
tests/fixtures/spec/tsv/canonical/leading-feff.expected.output  1b3e2b546ba65adee1ac85ddbab83633294ce7aa8a90bf55d6d1a873364fccd2
tests/fixtures/spec/tsv/canonical/mode-delimiters.expected.output  488e86e85b91de219c85e6512628f819f2593c799c3360ee995fcaa17def808b
tests/fixtures/spec/tsv/canonical/multi-empty-fields.expected.output  08bc5959dfb5c9962ba03565a321087008c2f223f1af3642e88111611f511ea0
tests/fixtures/spec/tsv/canonical/pad-empty.expected.output  7ddea6e2c31e3264a275e6e93e1c6d003f86e3b7211ac4d87f820e1436b4ee53
tests/fixtures/spec/tsv/canonical/quote-normalization.expected.output  a04a5e1ba0c7a5993b446c8bef566de417e6fe05ace3c4495ac7619c3790e566
tests/fixtures/spec/tsv/canonical/singleton-empty.expected.output  bd85bcdb8d4e613a79cb62d0903946ad10c83e63dc75f67614c159c0dbf4d184
tests/fixtures/spec/tsv/canonical/truncate-extra.expected.output  a0b4c7d56e15bff4f421e1ead2010401c7a5e215fe085d8778f91866a70b4491
```

## Documentation example results

`docs/examples/` contains one runnable example for each of C, C++, Rust, and
Go. Each example was built and run with the command recorded in
`docs/examples/README.md`, from the repository root, on 2026-12-19. All four
parse the shared `input.csv` under specification version `table-csv-1.0`.

| Example | Specification version | Command | Expected stdout | Result |
|---|---|---|---|---|
| C | `table-csv-1.0` | `mkdir -p /tmp/table-examples/c`<br>`cc -std=c11 -Wall -Wextra -Wpedantic -Ic/include docs/examples/c/example.c c/src/table.c c/src/table_alloc.c -o /tmp/table-examples/c/example`<br>`/tmp/table-examples/c/example` | identical capture below | pass (2026-12-19) |
| C++ | `table-csv-1.0` | `mkdir -p /tmp/table-examples/cpp`<br>`c++ -std=c++17 -Wall -Wextra -Wpedantic -Icpp/include docs/examples/cpp/example.cpp cpp/src/table.cpp -o /tmp/table-examples/cpp/example`<br>`/tmp/table-examples/cpp/example` | identical capture below | pass (2026-12-19) |
| Rust | `table-csv-1.0` | `cargo build --offline --lib --manifest-path rust/Cargo.toml`<br>`mkdir -p /tmp/table-examples/rust`<br>`rustc --edition 2021 -L rust/target/debug --extern table=rust/target/debug/libtable.rlib docs/examples/rust/example.rs -o /tmp/table-examples/rust/example`<br>`/tmp/table-examples/rust/example` | identical capture below | pass (2026-12-19) |
| Go | `table-csv-1.0` | `mkdir -p /tmp/table-examples/go`<br>`(cd go && GOTOOLCHAIN=local go build -o /tmp/table-examples/go/example ../docs/examples/go/example.go)`<br>`/tmp/table-examples/go/example` | identical capture below | pass (2026-12-19) |

The four captures are byte-identical, with SHA-256
`15a95b43c81a4b51b3e3fe57604f630d472efb74dff08e2d6956b54422f16a50`:

```text
header_count: 3
column[0]: name
column[1]: role
column[2]: note
cell[0][0]: Ada Lovelace
cell[0][1]: engineer
cell[0][2]: first, programmer
cell[1][0]: Grace Hopper
cell[1][1]: admiral
cell[1][2]: <empty>
canonical: "name,role,note\nAda Lovelace,engineer,\"first, programmer\"\nGrace Hopper,admiral,\n"
```

The commands in each row are the build-and-run commands from
`docs/examples/README.md`, executed verbatim from the repository root, with
shell continuation lines joined in the table. Enumerate the example sources
with:

```text
find docs/examples -type f ! -name README.md
```

## Rollback tuple selection

A release candidate never changes; any edit creates a new candidate. Rollback
selects exactly one previously recorded complete tuple and restores all of its
entries together. Mixing entries from different tuples is forbidden, so
rollback never combines a specification version, fixture version, ABI version,
or implementation revision from different contracts.

Selection rules:

1. Use the most recent recorded tuple that passed every release gate.
2. Copy all ten tuple entries verbatim from that record; never reconstruct one
   from a package manifest or a partial log.
3. If a canonical or identity change is required, record a new version
   decision in `dev/plans/checklist.md` instead of editing the tuple.
4. After a security or memory defect, withhold artifacts until the defect is
   fixed and reverified for the selected tuple.
5. Do not substitute a C ABI version while the C ABI entry is pending; a tuple
   with a pending ABI entry cannot serve as a rollback target for an ABI-bound
   release.

Selected rollback tuple: `none`. This is the first release record, so no
previous complete tuple exists. Fill this entry from the previous release
record when one is archived.

## Release gates

The Gate 5 release gates are defined in plan 050 and tracked in
`dev/plans/checklist.md`:

- specification and fixture gate;
- native implementation gate;
- canonical and identity gate;
- security and ownership gate;
- documentation gate;
- issue and blocker gate;
- release record gate: one complete tuple with C ABI version 1.0, packages
  rebuildable, and rollback selectable.

Last reviewed: 2026-12-19
