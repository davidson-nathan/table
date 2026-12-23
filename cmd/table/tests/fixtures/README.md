# CLI regression fixtures

Each directory under `regression/` is one CLI case. The harness in
`../../main_test.go` discovers cases in sorted directory order.

Each case contains:

| File | Meaning |
|---|---|
| `case.json` | An `args` array of command arguments, preserving spaces within arguments. |
| `stdin` | Input bytes, possibly empty. |
| `stdout.expected` | Exact standard output bytes. |
| `stderr.expected` | Expected standard error prefix, with one trailing newline ignored. |
| `status.expected` | Decimal exit status. |

The stderr prefix covers stable diagnostics while allowing additional wording.
Output bytes and trailing newlines are significant.

To add a case, create `regression/<case-name>/` with these files, then run
`go test ./cmd/table/ -run TestCLIRegressionCorpus` from the repository root.
