package config

import (
	"errors"
	"strings"
	"testing"
)

func TestParseDefaults(t *testing.T) {
	opts, err := Parse([]string{"."})
	if err != nil {
		t.Fatalf("Parse returned %v", err)
	}
	if opts.Mode != "auto" || opts.Header != "present" || opts.OutputHeader != "auto" ||
		opts.Ragged != "error" || opts.View != "rows" || opts.Output != "json" {
		t.Fatalf("unexpected defaults: %+v", opts)
	}
	if opts.Query != "." || opts.HasFile || opts.File != "" {
		t.Fatalf("unexpected positional arguments: %+v", opts)
	}
	if opts.Compact || opts.RawOutput || opts.SortKeys || opts.NullInput || opts.HasLimit {
		t.Fatalf("unexpected boolean defaults: %+v", opts)
	}
}

func TestParseLongOptionsAndPositionalFile(t *testing.T) {
	opts, err := Parse([]string{
		"--mode", "tsv",
		"--header", "absent",
		"--output-header", "present",
		"--ragged", "pad",
		"--view", "table",
		"--output", "csv",
		"--column", "a",
		"--column", "b",
		"--limit", "42",
		"--query", "ignored",
		"data.tsv",
	})
	if err == nil {
		t.Fatal("unknown --query option was accepted")
	}

	opts, err = Parse([]string{
		"--mode", "tsv",
		"--header", "absent",
		"--output-header", "present",
		"--ragged", "pad",
		"--view", "table",
		"--output", "csv",
		"--column", "a",
		"--column", "b",
		"--limit", "42",
		".rows",
		"data.tsv",
	})
	if err != nil {
		t.Fatalf("Parse returned %v", err)
	}
	if opts.Mode != "tsv" || opts.Header != "absent" || opts.OutputHeader != "present" ||
		opts.Ragged != "pad" || opts.View != "table" || opts.Output != "csv" {
		t.Fatalf("unexpected enum values: %+v", opts)
	}
	if len(opts.Columns) != 2 || opts.Columns[0] != "a" || opts.Columns[1] != "b" {
		t.Fatalf("unexpected columns: %#v", opts.Columns)
	}
	if !opts.HasLimit || opts.Limit != 42 {
		t.Fatalf("unexpected limit: %+v", opts)
	}
	if opts.Query != ".rows" || !opts.HasFile || opts.File != "data.tsv" {
		t.Fatalf("unexpected positional arguments: %+v", opts)
	}
}

func TestParseShortAliases(t *testing.T) {
	opts, err := Parse([]string{"-m", "csv", "-o", "tsv", "-c", "-r", "-S", "-n", "-h"})
	if err != nil {
		t.Fatalf("Parse returned %v", err)
	}
	if opts.Mode != "csv" || opts.Output != "tsv" || !opts.Compact || !opts.RawOutput ||
		!opts.SortKeys || !opts.NullInput || !opts.Help {
		t.Fatalf("short aliases were not applied: %+v", opts)
	}

	opts, err = Parse([]string{"--version"})
	if err != nil {
		t.Fatalf("Parse returned %v", err)
	}
	if !opts.Version {
		t.Fatal("--version was not recorded")
	}
}

func TestParseRejectsRepeatedScalarOptions(t *testing.T) {
	cases := [][]string{
		{"-m", "csv", "--mode", "tsv", "."},
		{"--header", "present", "--header", "absent", "."},
		{"--output-header", "auto", "--output-header", "present", "."},
		{"--ragged", "error", "--ragged", "pad", "."},
		{"--view", "rows", "--view", "table", "."},
		{"-o", "json", "--output", "csv", "."},
		{"--limit", "1", "--limit", "2", "."},
	}
	for _, args := range cases {
		_, err := Parse(args)
		var coded *Error
		if !errors.As(err, &coded) || coded.Code != ExitUsage {
			t.Fatalf("Parse(%q) = %v, want a usage error", args, err)
		}
		if !strings.Contains(coded.Message, "only once") {
			t.Fatalf("Parse(%q) message = %q", args, coded.Message)
		}
	}
}

func TestParseRejectsInvalidEnumValues(t *testing.T) {
	cases := [][]string{
		{"--mode", "xml", "."},
		{"--header", "maybe", "."},
		{"--output-header", "never", "."},
		{"--ragged", "strict", "."},
		{"--view", "graph", "."},
		{"--output", "yaml", "."},
	}
	for _, args := range cases {
		_, err := Parse(args)
		var coded *Error
		if !errors.As(err, &coded) || coded.Code != ExitUsage {
			t.Fatalf("Parse(%q) = %v, want a usage error", args, err)
		}
		if !strings.Contains(coded.Message, "invalid") {
			t.Fatalf("Parse(%q) message = %q", args, coded.Message)
		}
	}
}

func TestParseRejectsInvalidLimitValues(t *testing.T) {
	cases := []struct {
		args    []string
		message string
	}{
		{[]string{"--limit", "-1", "."}, "must not be negative"},
		{[]string{"--limit", "abc", "."}, "invalid limit value"},
		{[]string{"--limit", "1.5", "."}, "invalid limit value"},
	}
	for _, tc := range cases {
		_, err := Parse(tc.args)
		var coded *Error
		if !errors.As(err, &coded) || coded.Code != ExitUsage {
			t.Fatalf("Parse(%q) = %v, want a usage error", tc.args, err)
		}
		if !strings.Contains(coded.Message, tc.message) {
			t.Fatalf("Parse(%q) message = %q, want %q", tc.args, coded.Message, tc.message)
		}
	}
}

func TestParseRejectsMissingOptionArguments(t *testing.T) {
	for _, args := range [][]string{
		{"--mode"},
		{"--header"},
		{"--output"},
		{"--column"},
		{"--limit"},
	} {
		_, err := Parse(args)
		var coded *Error
		if !errors.As(err, &coded) || coded.Code != ExitUsage {
			t.Fatalf("Parse(%q) = %v, want a usage error", args, err)
		}
		if !strings.Contains(coded.Message, "needs an argument") {
			t.Fatalf("Parse(%q) message = %q", args, coded.Message)
		}
	}
}

func TestParseDoubleDashTerminator(t *testing.T) {
	opts, err := Parse([]string{"--mode", "csv", "--", "-query", "-file.csv"})
	if err != nil {
		t.Fatalf("Parse returned %v", err)
	}
	if opts.Query != "-query" || !opts.HasFile || opts.File != "-file.csv" {
		t.Fatalf("unexpected positional arguments: %+v", opts)
	}
}

func TestParseNullInput(t *testing.T) {
	opts, err := Parse([]string{"--null-input"})
	if err != nil {
		t.Fatalf("Parse returned %v", err)
	}
	if opts.Query != "." {
		t.Fatalf("null input query = %q, want %q", opts.Query, ".")
	}

	opts, err = Parse([]string{"--null-input", ".name"})
	if err != nil {
		t.Fatalf("Parse returned %v", err)
	}
	if opts.Query != ".name" {
		t.Fatalf("null input query = %q, want %q", opts.Query, ".name")
	}

	_, err = Parse([]string{"--null-input", ".", "file.csv"})
	if err == nil {
		t.Fatal("null input with a file was accepted")
	}
}

func TestParseRejectsJSONOptionsWithNativeOutput(t *testing.T) {
	for _, args := range [][]string{
		{"--output", "csv", "--compact", "."},
		{"--output", "tsv", "--raw-output", "."},
		{"-o", "csv", "--sort-keys", "."},
	} {
		_, err := Parse(args)
		var coded *Error
		if !errors.As(err, &coded) || coded.Code != ExitUsage {
			t.Fatalf("Parse(%q) = %v, want a usage error", args, err)
		}
		if !strings.Contains(coded.Message, "require JSON output") {
			t.Fatalf("Parse(%q) message = %q", args, coded.Message)
		}
	}
}

func TestParseRequiresExactlyOneQuery(t *testing.T) {
	_, err := Parse(nil)
	if err == nil || !strings.Contains(err.Error(), "missing query") {
		t.Fatalf("Parse(nil) = %v, want a missing query error", err)
	}
	_, err = Parse([]string{".", "a.csv", "b.csv"})
	if err == nil || !strings.Contains(err.Error(), "at most one input file") {
		t.Fatalf("Parse with two files = %v, want a file count error", err)
	}
}

func TestEffectiveInputMode(t *testing.T) {
	auto := &Options{Mode: "auto"}
	cases := []struct {
		name    string
		file    string
		hasFile bool
		want    string
		code    int
	}{
		{"csv extension", "data.csv", true, "csv", 0},
		{"tsv extension", "data.tsv", true, "tsv", 0},
		{"uppercase extension", "DATA.CSV", true, "csv", 0},
		{"mixed case extension", "DATA.TsV", true, "tsv", 0},
		{"unsupported extension", "data.txt", true, "", ExitInput},
		{"no extension", "data", true, "", ExitInput},
		{"stdin", "-", true, "", ExitInput},
		{"no file", "", false, "", ExitInput},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			got, err := auto.EffectiveInputMode(tc.file, tc.hasFile)
			if tc.code == 0 {
				if err != nil || got != tc.want {
					t.Fatalf("EffectiveInputMode(%q, %t) = %q, %v; want %q", tc.file, tc.hasFile, got, err, tc.want)
				}
				return
			}
			if err == nil || err.Code != tc.code {
				t.Fatalf("EffectiveInputMode(%q, %t) = %q, %v; want status %d", tc.file, tc.hasFile, got, err, tc.code)
			}
		})
	}

	explicit := &Options{Mode: "tsv"}
	if got, err := explicit.EffectiveInputMode("data.csv", true); err != nil || got != "tsv" {
		t.Fatalf("explicit mode = %q, %v; want tsv", got, err)
	}

	nullInput := &Options{Mode: "auto", NullInput: true}
	if _, err := nullInput.EffectiveInputMode("", false); err == nil || err.Code != ExitInput {
		t.Fatalf("null input auto mode = %v, want status %d", err, ExitInput)
	}
	nullInput.Mode = "csv"
	if got, err := nullInput.EffectiveInputMode("", false); err != nil || got != "csv" {
		t.Fatalf("null input explicit mode = %q, %v; want csv", got, err)
	}
}

func TestOutputMode(t *testing.T) {
	auto := &Options{Output: "auto"}
	if got := auto.OutputMode("tsv"); got != "tsv" {
		t.Fatalf("auto output = %q, want tsv", got)
	}
	explicit := &Options{Output: "json"}
	if got := explicit.OutputMode("csv"); got != "json" {
		t.Fatalf("explicit output = %q, want json", got)
	}
}

func TestUsageAndVersionLine(t *testing.T) {
	if !strings.Contains(Usage(), "usage: table [options] QUERY [FILE]") {
		t.Fatal("usage text is missing the command line")
	}
	if got := VersionLine(); got != "table "+Version {
		t.Fatalf("VersionLine() = %q", got)
	}
}
