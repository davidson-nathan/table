// Package config parses and validates the command-line options of the table
// command and provides the shared diagnostic type used by the other command
// packages.
package config

import (
	"flag"
	"fmt"
	"io"
	"path/filepath"
	"strconv"
	"strings"
)

// Exit statuses used by the command.
const (
	ExitOK         = 0
	ExitUsage      = 2
	ExitInput      = 3
	ExitQuery      = 4
	ExitEvaluation = 5
	ExitConversion = 6
	ExitOutput     = 7
	ExitInternal   = 8
)

// Version is the command version. It is a variable so a release build can
// override it with the linker.
var Version = "0.2.0"

// Error is a diagnostic that carries the process exit status it maps to and a
// stable category token for machine-classifiable stderr.
type Error struct {
	Code     int
	Category string
	Message  string
}

func (e *Error) Error() string {
	if e == nil {
		return ""
	}
	return e.Message
}

// Fail builds a diagnostic with an exit status and the category implied by it.
func Fail(code int, format string, args ...any) *Error {
	return FailCategory(defaultCategory(code), code, format, args...)
}

// FailCategory builds a diagnostic with an explicit category token. An empty
// category is used when the message already carries its own token.
func FailCategory(category string, code int, format string, args ...any) *Error {
	return &Error{Code: code, Category: category, Message: fmt.Sprintf(format, args...)}
}

func defaultCategory(code int) string {
	switch code {
	case ExitUsage:
		return "usage"
	case ExitInput:
		return "input"
	case ExitQuery:
		return "query"
	case ExitEvaluation:
		return "evaluation"
	case ExitConversion:
		return "shape"
	case ExitOutput:
		return "output"
	case ExitInternal:
		return "internal"
	default:
		return ""
	}
}

// Options holds the parsed command line.
type Options struct {
	Mode         string
	Header       string
	OutputHeader string
	Ragged       string
	View         string
	Output       string
	Columns      []string
	Compact      bool
	RawOutput    bool
	SortKeys     bool
	NullInput    bool
	Limit        int64
	HasLimit     bool
	Version      bool
	Help         bool
	Query        string
	File         string
	HasFile      bool
}

// Usage returns the command help text.
func Usage() string {
	return `usage: table [options] QUERY [FILE]

Query CSV or TSV documents and write JSON, CSV, or TSV.

FILE is omitted or "-" to read standard input.

options:
  -m, --mode MODE             input mode: auto, csv, tsv (default auto)
      --header POLICY         input header: present, absent (default present)
      --output-header POLICY  output header: auto, present, absent (default auto)
      --ragged POLICY         ragged rows: error, pad, truncate (default error)
      --view VIEW             input view: rows, table (default rows)
  -o, --output FORMAT         output format: json, csv, tsv, auto (default json)
      --column NAME           output column name (repeatable)
  -c, --compact               compact JSON output
  -r, --raw-output            write string results without JSON quotes
  -S, --sort-keys             sort JSON object keys
  -n, --null-input            evaluate QUERY once with null input
      --limit N               override the query work limit
      --version               print version and exit
  -h, --help                  print this help and exit
`
}

// VersionLine returns the text printed for --version.
func VersionLine() string {
	return "table " + Version
}

// Parse parses arguments. The returned Options is usable when the error is
// nil, including when --help or --version was selected.
func Parse(args []string) (*Options, error) {
	opts := &Options{
		Mode:         "auto",
		Header:       "present",
		OutputHeader: "auto",
		Ragged:       "error",
		View:         "rows",
		Output:       "json",
	}
	set := flag.NewFlagSet("table", flag.ContinueOnError)
	set.SetOutput(io.Discard)

	mode := newEnum("mode", []string{"auto", "csv", "tsv"}, &opts.Mode)
	set.Var(mode, "mode", "input mode")
	set.Var(mode, "m", "input mode")

	header := newEnum("header", []string{"present", "absent"}, &opts.Header)
	set.Var(header, "header", "input header policy")

	outputHeader := newEnum("output-header", []string{"auto", "present", "absent"}, &opts.OutputHeader)
	set.Var(outputHeader, "output-header", "output header policy")

	ragged := newEnum("ragged", []string{"error", "pad", "truncate"}, &opts.Ragged)
	set.Var(ragged, "ragged", "ragged row policy")

	view := newEnum("view", []string{"rows", "table"}, &opts.View)
	set.Var(view, "view", "input view")

	output := newEnum("output", []string{"json", "csv", "tsv", "auto"}, &opts.Output)
	set.Var(output, "output", "output format")
	set.Var(output, "o", "output format")

	set.Var(&listValue{target: &opts.Columns}, "column", "output column name")

	set.BoolVar(&opts.Compact, "c", false, "compact JSON output")
	set.BoolVar(&opts.Compact, "compact", false, "compact JSON output")
	set.BoolVar(&opts.RawOutput, "r", false, "raw string output")
	set.BoolVar(&opts.RawOutput, "raw-output", false, "raw string output")
	set.BoolVar(&opts.SortKeys, "S", false, "sort JSON object keys")
	set.BoolVar(&opts.SortKeys, "sort-keys", false, "sort JSON object keys")
	set.BoolVar(&opts.NullInput, "n", false, "evaluate once with null input")
	set.BoolVar(&opts.NullInput, "null-input", false, "evaluate once with null input")
	set.Var(&limitValue{target: &opts.Limit, set: &opts.HasLimit}, "limit", "query work limit")
	set.BoolVar(&opts.Version, "version", false, "print version and exit")
	set.BoolVar(&opts.Help, "h", false, "print help and exit")
	set.BoolVar(&opts.Help, "help", false, "print help and exit")

	if err := set.Parse(args); err != nil {
		return nil, Fail(ExitUsage, "%s", err)
	}

	if opts.Help || opts.Version {
		return opts, nil
	}

	if (opts.Output == "csv" || opts.Output == "tsv") && (opts.Compact || opts.RawOutput || opts.SortKeys) {
		return nil, Fail(ExitUsage, "--compact, --raw-output, and --sort-keys require JSON output")
	}

	rest := set.Args()
	if opts.NullInput {
		if len(rest) > 1 {
			return nil, Fail(ExitUsage, "null input accepts at most a query and no file")
		}
		opts.Query = "."
		if len(rest) == 1 {
			opts.Query = rest[0]
		}
		return opts, nil
	}

	if len(rest) == 0 {
		return nil, Fail(ExitUsage, "missing query")
	}
	if len(rest) > 2 {
		return nil, Fail(ExitUsage, "expected at most one input file")
	}
	opts.Query = rest[0]
	if len(rest) == 2 {
		opts.File = rest[1]
		opts.HasFile = true
	}
	return opts, nil
}

// EffectiveInputMode resolves the concrete input mode. Auto mode needs a
// recognizable file extension because streams carry no filename.
func (o *Options) EffectiveInputMode(filePath string, hasFile bool) (string, *Error) {
	if o.Mode != "auto" {
		return o.Mode, nil
	}
	if o.NullInput || !hasFile || filePath == "-" {
		return "", FailCategory("mode", ExitInput, "mode auto requires a file extension; use --mode csv or --mode tsv")
	}
	switch strings.ToLower(filepath.Ext(filePath)) {
	case ".csv":
		return "csv", nil
	case ".tsv":
		return "tsv", nil
	default:
		return "", FailCategory("mode", ExitInput, "%s: cannot determine mode from the file extension; use --mode csv or --mode tsv", filePath)
	}
}

// OutputMode resolves the concrete output format from the effective input
// mode when auto output was selected.
func (o *Options) OutputMode(inputMode string) string {
	if o.Output == "auto" {
		return inputMode
	}
	return o.Output
}

type enumValue struct {
	name    string
	allowed []string
	target  *string
	set     bool
}

func newEnum(name string, allowed []string, target *string) *enumValue {
	return &enumValue{name: name, allowed: allowed, target: target}
}

func (v *enumValue) String() string {
	if v.target == nil {
		return ""
	}
	return *v.target
}

func (v *enumValue) Set(raw string) error {
	if v.set {
		return fmt.Errorf("%s may be given only once", v.name)
	}
	for _, candidate := range v.allowed {
		if raw == candidate {
			v.set = true
			*v.target = raw
			return nil
		}
	}
	return fmt.Errorf("invalid %s value %q (want %s)", v.name, raw, strings.Join(v.allowed, ", "))
}

type listValue struct {
	target *[]string
}

func (v *listValue) String() string { return "" }

func (v *listValue) Set(raw string) error {
	*v.target = append(*v.target, raw)
	return nil
}

type limitValue struct {
	target *int64
	set    *bool
}

func (v *limitValue) String() string { return "" }

func (v *limitValue) Set(raw string) error {
	if *v.set {
		return fmt.Errorf("limit may be given only once")
	}
	value, err := strconv.ParseInt(raw, 10, 64)
	if err != nil {
		return fmt.Errorf("invalid limit value %q", raw)
	}
	if value < 0 {
		return fmt.Errorf("limit must not be negative")
	}
	if value == 0 {
		return fmt.Errorf("limit must be greater than zero")
	}
	*v.target = value
	*v.set = true
	return nil
}
