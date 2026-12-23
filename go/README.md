# table for Go

A Go module for parsing and encoding CSV and TSV. It provides semantic tables,
source-preserving trees, structured errors, and resource limits.

## Build

The module requires Go 1.22 or newer. Run the following from the repository root.

```sh
go -C go build ./...
```

## Usage

The `table` package provides `Parse`, `ParseReader`, and `ParseFile` for
semantic tables. Use `ParseLossless`, `ParseReaderLossless`, or
`ParseFileLossless` to retain the original source bytes and access source spans.

See the [Go example](../docs/examples/go/example.go) and its
[build instructions](../docs/examples/README.md). The
[format specification](../docs/table-format-specification.md) defines the
accepted syntax and canonical output.

## Tests

Run `go -C go test ./...` from the repository root.
