# C++ fuzz harnesses

The lexer, parser, and marshal replay executables read the corresponding
shared seeds under `tests/fixtures/fuzz/`. They use bounded limits and check
deterministic results, source identity, and canonical roundtrips where applicable.

Build and run the replays with the C++ test suite from the repository root

```sh
make test-cpp
```
