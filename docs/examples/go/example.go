package main

import (
	"fmt"
	"os"

	"github.com/davidson-nathan/table/go"
)

func printValue(label, value string) {
	if value == "" {
		fmt.Printf("%s: <empty>\n", label)
		return
	}
	fmt.Printf("%s: %s\n", label, value)
}

func canonicalLine(data []byte) []byte {
	output := make([]byte, 0, len(data)+12)
	output = append(output, "canonical: \""...)
	for _, b := range data {
		switch b {
		case '\\':
			output = append(output, '\\', '\\')
		case '"':
			output = append(output, '\\', '"')
		case '\n':
			output = append(output, '\\', 'n')
		case '\r':
			output = append(output, '\\', 'r')
		case '\t':
			output = append(output, '\\', 't')
		default:
			output = append(output, b)
		}
	}
	output = append(output, '"', '\n')
	return output
}

func main() {
	options := table.DefaultOptions()
	options.Mode = table.ModeCsv
	options.Header = table.HeaderPresent

	parsed, err := table.ParseFile("docs/examples/input.csv", options)
	if err != nil {
		fmt.Fprintf(os.Stderr, "parse failed: %v\n", err)
		os.Exit(1)
	}

	fmt.Printf("header_count: %d\n", parsed.ColumnCount())
	for column, name := range parsed.ColumnNames() {
		printValue(fmt.Sprintf("column[%d]", column), name)
	}

	for row := 0; row < parsed.RowCount(); row++ {
		for column := 0; column < parsed.ColumnCount(); column++ {
			cell, ok := parsed.Cell(row, column)
			if !ok {
				fmt.Fprintln(os.Stderr, "cell lookup failed")
				os.Exit(1)
			}
			printValue(fmt.Sprintf("cell[%d][%d]", row, column), cell)
		}
	}

	canonical, err := parsed.CanonicalBytes(options.Limits)
	if err != nil {
		fmt.Fprintf(os.Stderr, "encode failed: %v\n", err)
		os.Exit(1)
	}
	if _, err := os.Stdout.Write(canonicalLine(canonical)); err != nil {
		fmt.Fprintf(os.Stderr, "write failed: %v\n", err)
		os.Exit(1)
	}
}
