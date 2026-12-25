# table for Rust

Parse and encode CSV and TSV with the independent Rust implementation.

## Quick start

The crate is in `rust/` and uses Rust 2021. For a local Cargo project, add
`table = { path = "/path/to/repository/rust" }` under `[dependencies]`.

```rust
use table::{parse, HeaderMode, Mode, Options};

fn main() -> Result<(), Box<dyn std::error::Error>> {
    let options = Options {
        mode: Mode::Csv,
        header: HeaderMode::Present,
        ..Options::defaults()
    };
    let parsed = parse(b"name,role\nAda,engineer\n", options)?;
    if let Some(name) = parsed.cell(0, 0) {
        println!("{name}");
    }
    Ok(())
}
```

## Common operations

- Use `parse_file` or `parse_reader` for files or streams.
- Use `canonical_bytes` to encode a table.
- Use the `parse_lossless` family to retain source bytes and spans.

See the [runnable examples](../docs/examples/README.md) and
[API reference](../docs/table-api.md).
