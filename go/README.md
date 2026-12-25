# table for Go

Parse and encode CSV and TSV with the independent Go implementation.

## Quick start

The Go module is in `go/` and requires Go 1.22 or newer. For a local example,
save this as `example.go` and run `go run /path/to/example.go` from that directory.

```go
package main

import (
    "fmt"
    "log"
    "table"
)

func main() {
    options := table.DefaultOptions()
    options.Mode = table.ModeCsv
    options.Header = table.HeaderPresent

    parsed, err := table.Parse([]byte("name,role\nAda,engineer\n"), options)
    if err != nil {
        log.Fatal(err)
    }
    if name, ok := parsed.Cell(0, 0); ok {
        fmt.Println(name)
    }
}
```

## Common operations

- Use `ParseFile` or `ParseReader` for files or streams.
- Use `CanonicalBytes` to encode a table.
- Use the `ParseLossless` family to retain source bytes and spans.

See the [Go API reference](API.md) and [runnable examples](../docs/examples/README.md).
