# C specification runner

`spec_runner.c` discovers the shared fixture tree directly. It validates the
mode and category directories, source extensions, companion names and
categories, companion syntax, and bytewise fixture order before executing each
source exactly once. Successful cases compare semantic values and exact
canonical bytes. Rejected and limited cases compare stable diagnostic fields.

Run it with:

```text
make test-spec-c
```

The CMake test target accepts a fixture root argument for focused runner
validation.
