# table for Rust

A Rust library for parsing and encoding CSV and TSV. It provides semantic
tables, source-preserving trees, structured errors, and resource limits.

## Build

Run the following from the repository root.

```sh
cargo build --manifest-path rust/Cargo.toml
```

The crate uses the 2021 edition.

## Usage

The `table` crate provides `parse`, `parse_reader`, and `parse_file` for
semantic tables. The corresponding `parse_lossless` variants retain the
original source bytes. Parsing returns a `Result` with a `TableError` on failure.

See the [Rust example](../docs/examples/rust/example.rs) and its
[build instructions](../docs/examples/README.md). The
[format specification](../docs/table-format-specification.md) defines the
accepted syntax and canonical output.

## Tests

Run `cargo test --manifest-path rust/Cargo.toml` from the repository root.
