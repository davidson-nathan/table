# Go fuzz harnesses

The package provides `FuzzLexer`, `FuzzParser`, and `FuzzMarshal`. The
committed-seed test replays the shared inputs under `tests/fixtures/fuzz/`
with bounded options and checks determinism, identity, and roundtrips.

Run the committed seeds from the repository root

```sh
go -C go test ./tests/fuzz
```

For a bounded fuzzing session, select a single target

```sh
go -C go test ./tests/fuzz -run '^$' -fuzz '^FuzzLexer$' -fuzztime 10s
```
