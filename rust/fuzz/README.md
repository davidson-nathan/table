# Rust fuzz harnesses

The lexer, parser, and marshal replay tests read the shared seeds under
`tests/fixtures/fuzz/`. They check deterministic parsing, source identity,
and canonical roundtrips where applicable, using bounded options.

Run the replays from the repository root

```sh
cargo test --manifest-path rust/Cargo.toml --test lexer_replay --test parser_replay --test marshal_replay
```
