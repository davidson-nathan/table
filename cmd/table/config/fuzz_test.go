package config

import (
	"strings"
	"testing"
)

func FuzzOptionsParse(f *testing.F) {
	f.Add("")
	f.Add("--mode csv .")
	f.Add("-n --limit 5 '.'")
	f.Add("--output tsv --column a --column b . data.tsv")
	f.Add("--header absent --ragged pad --view table --output-header present . file.csv")
	f.Add("-- -weird-query")
	f.Fuzz(func(t *testing.T, input string) {
		opts, err := Parse(strings.Fields(input))
		if opts == nil {
			return
		}
		checkOptionEnum(t, "mode", opts.Mode, "auto", "csv", "tsv")
		checkOptionEnum(t, "header", opts.Header, "present", "absent")
		checkOptionEnum(t, "output-header", opts.OutputHeader, "auto", "present", "absent")
		checkOptionEnum(t, "ragged", opts.Ragged, "error", "pad", "truncate")
		checkOptionEnum(t, "view", opts.View, "rows", "table")
		checkOptionEnum(t, "output", opts.Output, "json", "csv", "tsv", "auto")
		if err == nil && !opts.Help && !opts.Version && opts.Query == "" {
			t.Fatal("successful parse without a query")
		}
	})
}

func checkOptionEnum(t *testing.T, name, value string, allowed ...string) {
	t.Helper()
	for _, candidate := range allowed {
		if value == candidate {
			return
		}
	}
	t.Fatalf("%s has invalid value %q", name, value)
}
