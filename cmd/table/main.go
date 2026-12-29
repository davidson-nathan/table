// Command table queries CSV and TSV documents with a jq-like query language
// and writes JSON, CSV, or TSV.
package main

import (
	"errors"
	"fmt"
	"io"
	"os"
	"strings"

	"github.com/davidson-nathan/table/go"
	"table-cli/cmd/table/adapter"
	"table-cli/cmd/table/config"
	"table-cli/cmd/table/output"
	"table-cli/cmd/table/query"
)

func main() {
	os.Exit(run(os.Args[1:], os.Stdin, os.Stdout, os.Stderr))
}

func run(args []string, stdin io.Reader, stdout, stderr io.Writer) int {
	opts, err := config.Parse(args)
	if err != nil {
		return fail(stderr, err)
	}
	if opts.Help {
		return writeOutput(stdout, stderr, []byte(config.Usage()))
	}
	if opts.Version {
		return writeOutput(stdout, stderr, []byte(fmt.Sprintln(config.VersionLine())))
	}

	limits := query.DefaultLimits()
	if opts.HasLimit {
		limits.MaxWork = opts.Limit
	}
	program, queryErr := query.ParseProgram([]byte(opts.Query), limits)
	if queryErr != nil {
		return fail(stderr, queryDiagnostic(queryErr))
	}

	inputMode, modeErr := opts.EffectiveInputMode(opts.File, opts.HasFile)
	if modeErr != nil {
		return fail(stderr, modeErr)
	}
	target := opts.OutputMode(inputMode)
	if target != "json" && (opts.Compact || opts.RawOutput || opts.SortKeys) {
		return fail(stderr, config.Fail(config.ExitUsage, "--compact, --raw-output, and --sort-keys require JSON output"))
	}
	if target == "json" && (len(opts.Columns) > 0 || opts.OutputHeader != "auto") {
		return fail(stderr, config.Fail(config.ExitUsage, "--column and --output-header require CSV or TSV output"))
	}

	input := any(nil)
	source := adapter.Metadata{}
	if !opts.NullInput {
		tableOptions := table.Options{
			Mode:   tableMode(opts.Mode),
			Header: headerMode(opts.Header),
			Ragged: raggedPolicy(opts.Ragged),
			Limits: table.DefaultLimits(),
		}
		var parsed *table.Table
		var parseErr error
		if opts.HasFile && opts.File != "-" {
			parsed, parseErr = table.ParseFile(opts.File, tableOptions)
		} else {
			parsed, parseErr = table.ParseReader(stdin, tableOptions)
		}
		if parseErr != nil {
			return fail(stderr, inputDiagnostic(opts.File, opts.HasFile, parseErr))
		}
		input, source = adapter.Input(parsed, opts.View)
	}

	results, evalErr := program.Eval(input)
	if evalErr != nil {
		return fail(stderr, queryDiagnostic(evalErr))
	}

	if target == "json" {
		data, encodeErr := output.EncodeJSON(results, output.JSONOptions{
			Compact:  opts.Compact,
			Raw:      opts.RawOutput,
			SortKeys: opts.SortKeys,
		})
		if encodeErr != nil {
			return fail(stderr, encodeErr)
		}
		return writeOutput(stdout, stderr, data)
	}

	if len(results) != 1 {
		return fail(stderr, config.Fail(config.ExitConversion, "native output requires exactly one result, got %d", len(results)))
	}
	data, encodeErr := output.EncodeTable(results[0], output.TableOptions{
		Target:       targetMode(target),
		OutputHeader: opts.OutputHeader,
		Columns:      opts.Columns,
		Ragged:       opts.Ragged,
		Source:       source,
	})
	if encodeErr != nil {
		return fail(stderr, encodeErr)
	}
	return writeOutput(stdout, stderr, data)
}

func writeOutput(stdout, stderr io.Writer, data []byte) int {
	if len(data) == 0 {
		return config.ExitOK
	}
	if _, err := stdout.Write(data); err != nil {
		return fail(stderr, config.Fail(config.ExitOutput, "cannot write output: %s", err))
	}
	return config.ExitOK
}

func fail(stderr io.Writer, err error) int {
	var coded *config.Error
	if errors.As(err, &coded) {
		if coded.Category != "" {
			_, _ = fmt.Fprintf(stderr, "table: %s: %s\n", coded.Category, coded.Message)
		} else {
			_, _ = fmt.Fprintf(stderr, "table: %s\n", coded.Message)
		}
		return coded.Code
	}
	_, _ = fmt.Fprintf(stderr, "table: internal: %s\n", err)
	return config.ExitInternal
}

func inputDiagnostic(path string, hasPath bool, err error) *config.Error {
	message := describeTableError(err)
	if hasPath && path != "" && path != "-" {
		message = path + ": " + message
	}
	return config.Fail(config.ExitInput, "%s", message)
}

func describeTableError(err error) string {
	var structured *table.Error
	if errors.As(err, &structured) {
		message := string(structured.Category())
		if limit, ok := structured.Limit(); ok {
			message += " (" + limit + ")"
		}
		if position, ok := structured.Position(); ok {
			message += fmt.Sprintf(" at line %d, column %d", position.Line, position.Column)
		}
		return message
	}
	return strings.TrimPrefix(err.Error(), "table: ")
}

func queryDiagnostic(err error) *config.Error {
	code := config.ExitQuery
	var structured *query.Error
	if errors.As(err, &structured) {
		switch structured.Category() {
		case query.CategoryQuery:
			code = config.ExitQuery
		case query.CategoryLimit, query.CategoryEvaluation:
			code = config.ExitEvaluation
		case query.CategoryConversion:
			code = config.ExitConversion
		}
	}
	// The query error text already carries its own category token.
	return config.FailCategory("", code, "%s", err)
}

func tableMode(value string) table.Mode {
	switch value {
	case "csv":
		return table.ModeCsv
	case "tsv":
		return table.ModeTsv
	default:
		return table.ModeAuto
	}
}

func targetMode(value string) table.Mode {
	if value == "tsv" {
		return table.ModeTsv
	}
	return table.ModeCsv
}

func headerMode(value string) table.HeaderMode {
	if value == "present" {
		return table.HeaderPresent
	}
	return table.HeaderAbsent
}

func raggedPolicy(value string) table.RaggedPolicy {
	switch value {
	case "pad":
		return table.RaggedPadEmpty
	case "truncate":
		return table.RaggedTruncate
	default:
		return table.RaggedError
	}
}
