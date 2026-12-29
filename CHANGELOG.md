# Changelog

## [0.3.0] — 2026-12-29

### Added

- Add WebAssembly bindings for JavaScript and TypeScript in browsers
  and web workers.
- Support pip installation from Git with bundled C sources.

### Changed

- Consolidate generated build outputs under `build/`.
- Reorganize public language guides and add browser examples.
- Verify release artifact versions against the Git tag.

### Fixed

- Report CLI write failures for help and version output.
- Resolve static analysis findings across language bindings.

## [0.2.0] — 2026-12-26

### Added

- Add a CSV/TSV query CLI with JSON, CSV, and TSV output.
- Add independent C, C++, Rust, and Go table implementations.
- Add Python and JavaScript/TypeScript bindings through the stable C ABI.
- Add lossless parsing, canonical encoding, structured diagnostics,
  and configurable resource limits.
- Add native SDK archives and a checksum-verifying installer.
- Add language-specific guides and runnable examples.

### Changed

- Align library, CLI, and npm package versions to 0.2.0.
- Set the Go module path to github.com/davidson-nathan/table/go.
- Support building the Node binding on macOS.
- Restrict the published native npm package to Linux x64.

### Fixed

- Correct TypeScript negative-type test validation.
- Correct the Go module imports used by the CLI and examples.
