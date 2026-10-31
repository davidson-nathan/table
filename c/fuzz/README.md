# C fuzz harnesses

The lexer, parser, and marshal replay targets are bounded deterministic
executables. Each target discovers every direct `.csv` and `.tsv` seed in its
matching shared root, replays it twice to check determinism, then applies eight
fixed byte mutations with finite parser and encoder limits. Expected parse
errors are normal outcomes. Successful marshal cases must reparse to equal
semantic tables and produce idempotent canonical bytes.

The targets are built and executed as part of the C test suite:

```text
make test-c
```
