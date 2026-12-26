# table for Go

Parse and encode CSV and TSV with the independent Go implementation.

## Quick start

Requires Go 1.22 or newer. Install the module in your Go project with

```sh
go get github.com/davidson-nathan/table/go
```

To update an existing dependency, run

```sh
go get github.com/davidson-nathan/table/go@latest
```

```go
package main

import (
    "fmt"
    "log"

    "github.com/davidson-nathan/table/go"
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
