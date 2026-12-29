package main

import (
	"bytes"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
)

func runCLI(args []string, stdin string) (stdout, stderr string, status int) {
	var out, errOut bytes.Buffer
	status = run(args, strings.NewReader(stdin), &out, &errOut)
	return out.String(), errOut.String(), status
}

func requireRun(t *testing.T, args []string, stdin, wantStdout string) {
	t.Helper()
	stdout, stderr, status := runCLI(args, stdin)
	if status != 0 {
		t.Fatalf("run(%q) status = %d, stderr = %q", args, status, stderr)
	}
	if stderr != "" {
		t.Fatalf("run(%q) stderr = %q, want empty", args, stderr)
	}
	if stdout != wantStdout {
		t.Fatalf("run(%q) stdout = %q, want %q", args, stdout, wantStdout)
	}
}

func requireFailure(t *testing.T, args []string, stdin string, wantStatus int, stderrPrefix string) (stdout, stderr string) {
	t.Helper()
	stdout, stderr, status := runCLI(args, stdin)
	if status != wantStatus {
		t.Fatalf("run(%q) status = %d, want %d (stderr %q)", args, status, wantStatus, stderr)
	}
	if stdout != "" {
		t.Fatalf("run(%q) stdout = %q, want empty on failure", args, stdout)
	}
	if !strings.HasPrefix(stderr, stderrPrefix) {
		t.Fatalf("run(%q) stderr = %q, want prefix %q", args, stderr, stderrPrefix)
	}
	return stdout, stderr
}

func writeInputFile(t *testing.T, name, content string) string {
	t.Helper()
	path := filepath.Join(t.TempDir(), name)
	if err := os.WriteFile(path, []byte(content), 0o600); err != nil {
		t.Fatalf("write %s: %v", path, err)
	}
	return path
}

func TestRunJSONRowsFromCSV(t *testing.T) {
	requireRun(t, []string{"--mode", "csv", "."}, "name,age\nAlice,30\n", `[
  {
    "name": "Alice",
    "age": "30"
  }
]
`)
}

func TestRunJSONRowsFromTSV(t *testing.T) {
	requireRun(t, []string{"--mode", "tsv", "--compact", "."}, "name\tage\nAlice\t30\n", "[{\"name\":\"Alice\",\"age\":\"30\"}]\n")
}

func TestRunAutoMode(t *testing.T) {
	t.Run("stdin is rejected", func(t *testing.T) {
		requireFailure(t, []string{"."}, "a,b\n", 3, "table: mode: mode auto requires a file extension")
	})
	t.Run("dash is rejected", func(t *testing.T) {
		requireFailure(t, []string{".", "-"}, "a,b\n", 3, "table: mode: mode auto requires a file extension")
	})
	t.Run("csv extension is resolved", func(t *testing.T) {
		path := writeInputFile(t, "data.csv", "a,b\n1,2\n")
		requireRun(t, []string{"--compact", ".", path}, "", "[{\"a\":\"1\",\"b\":\"2\"}]\n")
	})
	t.Run("tsv extension is resolved", func(t *testing.T) {
		path := writeInputFile(t, "DATA.TSV", "a\tb\n1\t2\n")
		requireRun(t, []string{"--compact", ".", path}, "", "[{\"a\":\"1\",\"b\":\"2\"}]\n")
	})
	t.Run("unsupported extension is rejected before opening", func(t *testing.T) {
		path := filepath.Join(t.TempDir(), "missing.txt")
		_, stderr := requireFailure(t, []string{".", path}, "", 3, "table: mode: "+path+": cannot determine mode")
		if !strings.Contains(stderr, "--mode csv") {
			t.Fatalf("stderr = %q, want a remediation", stderr)
		}
	})
	t.Run("explicit mode overrides the extension", func(t *testing.T) {
		path := writeInputFile(t, "data.txt", "a,b\n1,2\n")
		requireRun(t, []string{"--mode", "csv", "--compact", ".", path}, "", "[{\"a\":\"1\",\"b\":\"2\"}]\n")
	})
}

func TestRunHeaderPolicies(t *testing.T) {
	requireRun(t, []string{"--mode", "csv", "--header", "absent", "--compact", "."}, "Alice,30\nBob,20\n", "[[\"Alice\",\"30\"],[\"Bob\",\"20\"]]\n")
	requireRun(t, []string{"--mode", "csv", "--header", "present", "--compact", "."}, "name,age\nAlice,30\n", "[{\"name\":\"Alice\",\"age\":\"30\"}]\n")
}

func TestRunRaggedPolicies(t *testing.T) {
	t.Run("error", func(t *testing.T) {
		requireFailure(t, []string{"--mode", "csv", "."}, "a,b,c\n1,2\n", 3, "table: input: invalid-row-width")
	})
	t.Run("pad", func(t *testing.T) {
		requireRun(t, []string{"--mode", "csv", "--ragged", "pad", "--compact", "."}, "a,b,c\n1,2\n", "[{\"a\":\"1\",\"b\":\"2\",\"c\":\"\"}]\n")
	})
	t.Run("truncate", func(t *testing.T) {
		requireRun(t, []string{"--mode", "csv", "--ragged", "truncate", "--compact", "."}, "a,b\n1,2,3\n", "[{\"a\":\"1\",\"b\":\"2\"}]\n")
	})
	t.Run("pad rejects a wider row", func(t *testing.T) {
		requireFailure(t, []string{"--mode", "csv", "--ragged", "pad", "."}, "a,b\n1,2,3\n", 3, "table: input: invalid-row-width")
	})
	t.Run("truncate rejects a narrower row", func(t *testing.T) {
		requireFailure(t, []string{"--mode", "csv", "--ragged", "truncate", "."}, "a,b\n1\n", 3, "table: input: invalid-row-width")
	})
}

func TestRunViews(t *testing.T) {
	requireRun(t, []string{"--mode", "csv", "--view", "table", "--compact", "."}, "name,age\nAlice,30\n",
		"{\"header\":true,\"columns\":[\"name\",\"age\"],\"rows\":[{\"name\":\"Alice\",\"age\":\"30\"}]}\n")
	requireRun(t, []string{"--mode", "csv", "--view", "table", "--output", "csv", "."}, "name,age\nAlice,30\n", "name,age\nAlice,30\n")
	requireRun(t, []string{"--mode", "csv", "--header", "absent", "--view", "table", "--compact", "."}, "Alice,30\n",
		"{\"header\":false,\"columns\":[],\"rows\":[[\"Alice\",\"30\"]]}\n")
}

func TestRunTableViewHeaderlessRoundTrip(t *testing.T) {
	requireRun(t, []string{"--mode", "csv", "--header", "absent", "--view", "table", "--output", "csv", "."},
		"Alice,30\nBob,20\n", "Alice,30\nBob,20\n")
}

func TestRunNativeOutputPreservesSpecialCells(t *testing.T) {
	t.Run("csv", func(t *testing.T) {
		requireRun(t, []string{"--null-input", "--mode", "csv", "--output", "csv", `[["\ufefflead", "a\nb", "e\"f"]]`}, "",
			"\"\ufefflead\",\"a\nb\",\"e\"\"f\"\n")
	})
	t.Run("tsv", func(t *testing.T) {
		requireRun(t, []string{"--null-input", "--mode", "csv", "--output", "tsv", `[["\ufefflead", "a\nb", "c\td", "e\"f"]]`}, "",
			"\"\ufefflead\"\t\"a\nb\"\t\"c\td\"\t\"e\"\"f\"\n")
	})
	t.Run("csv rejects a tab cell", func(t *testing.T) {
		// The table CSV grammar forbids control characters, so a tab cell has no
		// CSV representation even when quoted.
		requireFailure(t, []string{"--null-input", "--mode", "csv", "--output", "csv", `[["c\td"]]`}, "",
			7, "table: output: cannot represent table output: invalid-control")
	})
}

func TestRunRaggedOnQueryRows(t *testing.T) {
	base := []string{"--null-input", "--mode", "csv", "--output", "csv"}
	t.Run("pad fills short rows", func(t *testing.T) {
		requireRun(t, append(base, "--ragged", "pad", `[["a","b"],["c"]]`), "", "a,b\nc,\n")
	})
	t.Run("truncate drops extra cells", func(t *testing.T) {
		requireRun(t, append(base, "--ragged", "truncate", `[["a"],["b","c"]]`), "", "a\nb\n")
	})
	t.Run("pad rejects a wider row", func(t *testing.T) {
		requireFailure(t, append(base, "--ragged", "pad", `[["a"],["b","c"]]`), "", 6, "table: shape: row 1 has width 2, expected 1")
	})
	t.Run("truncate rejects a narrower row", func(t *testing.T) {
		requireFailure(t, append(base, "--ragged", "truncate", `[["a","b"],["c"]]`), "", 6, "table: shape: row 1 has width 1, expected 2")
	})
}

func TestRunConversion(t *testing.T) {
	requireRun(t, []string{"--mode", "csv", "--output", "tsv", "."}, "name,age\nAlice,30\n", "name\tage\nAlice\t30\n")
	requireRun(t, []string{"--mode", "tsv", "--output", "csv", "."}, "name\tage\nAlice\t30\n", "name,age\nAlice,30\n")
	requireRun(t, []string{"--mode", "tsv", "--output", "auto", "."}, "name\tage\nAlice\t30\n", "name\tage\nAlice\t30\n")
	requireRun(t, []string{"--mode", "csv", "--output", "auto", "."}, "name,age\nAlice,30\n", "name,age\nAlice,30\n")
}

func TestRunOutputHeader(t *testing.T) {
	t.Run("auto preserves a source header", func(t *testing.T) {
		requireRun(t, []string{"--mode", "csv", "--output", "csv", "."}, "name,age\nAlice,30\n", "name,age\nAlice,30\n")
	})
	t.Run("auto omits a headerless header", func(t *testing.T) {
		requireRun(t, []string{"--mode", "csv", "--header", "absent", "--output", "csv", "."}, "Alice,30\n", "Alice,30\n")
	})
	t.Run("absent suppresses the header", func(t *testing.T) {
		requireRun(t, []string{"--mode", "csv", "--output", "csv", "--output-header", "absent", "."}, "name,age\nAlice,30\n", "Alice,30\n")
	})
	t.Run("present rejects a column count mismatch", func(t *testing.T) {
		requireFailure(t, []string{"--mode", "csv", "--header", "absent", "--output", "csv", "--output-header", "present", "."}, "Alice,30\n", 6, "table: column: output header has 0 column names for 2 columns")
	})
	t.Run("present requires columns for an empty table", func(t *testing.T) {
		requireFailure(t, []string{"--mode", "csv", "--header", "absent", "--output", "csv", "--output-header", "present", "."}, "", 6, "table: column: output header requires column names")
	})
	t.Run("present uses explicit columns", func(t *testing.T) {
		requireRun(t, []string{"--mode", "csv", "--header", "absent", "--output", "csv", "--output-header", "present", "--column", "name", "--column", "age", "."}, "Alice,30\n", "name,age\nAlice,30\n")
	})
}

func TestRunColumns(t *testing.T) {
	t.Run("repeated columns select and reorder", func(t *testing.T) {
		requireRun(t, []string{"--mode", "csv", "--output", "csv", "--column", "age", "--column", "name", "."}, "name,age\nAlice,30\n", "age,name\n30,Alice\n")
	})
	t.Run("duplicate columns", func(t *testing.T) {
		requireFailure(t, []string{"--mode", "csv", "--output", "csv", "--column", "name", "--column", "name", "."}, "name,age\nAlice,30\n", 6, "table: column: duplicate output column")
	})
	t.Run("missing object field", func(t *testing.T) {
		requireFailure(t, []string{"--mode", "csv", "--output", "csv", "[.[] | {name}]"}, "name,age\nAlice,30\n", 6, "table: column: row is missing output column")
	})
	t.Run("unknown object field", func(t *testing.T) {
		requireFailure(t, []string{"--mode", "csv", "--output", "csv", "[.[] | {name, extra: \"x\"}]"}, "name,age\nAlice,30\n", 6, "table: column: object field")
	})
}

func TestRunCellTypeErrors(t *testing.T) {
	base := []string{"--mode", "csv", "--output", "csv"}
	requireFailure(t, append(base, "[.[] | [.name, (.age | tonumber)]]"), "name,age\nAlice,30\n", 6, "table: shape: row 0 cell 1 is not a string")
	requireFailure(t, append(base, "[.[] | [.name, null]]"), "name,age\nAlice,30\n", 6, "table: shape: row 0 cell 1 is not a string")
	requireFailure(t, append(base, "[.[] | {name: .name, age: (.age | tonumber)}]"), "name,age\nAlice,30\n", 6, "table: shape: output column \"age\" is not a string cell")
}

func TestRunShapeErrors(t *testing.T) {
	base := []string{"--mode", "csv", "--output", "csv"}
	t.Run("scalar", func(t *testing.T) {
		requireFailure(t, append(base, ".[0] | .name"), "name,age\nAlice,30\n", 6, "table: shape: native output requires exactly one array or table envelope result")
	})
	t.Run("multiple results", func(t *testing.T) {
		_, stderr := requireFailure(t, append(base, ".[]"), "name,age\nAlice,30\nBob,20\n", 6, "table: shape: native output requires exactly one result")
		if !strings.Contains(stderr, "got 2") {
			t.Fatalf("stderr = %q, want the result count", stderr)
		}
	})
	t.Run("mixed rows", func(t *testing.T) {
		requireFailure(t, append(base, "[.[0], [.[0] | .name]]"), "name,age\nAlice,30\n", 6, "table: shape: native table rows mix arrays and objects")
	})
	t.Run("nested cell", func(t *testing.T) {
		requireFailure(t, append(base, "[[[1,2]]]"), "name,age\nAlice,30\n", 6, "table: shape: row 0 cell 0 is not a string")
	})
}

func TestRunQueryErrors(t *testing.T) {
	t.Run("parse error", func(t *testing.T) {
		requireFailure(t, []string{"--mode", "csv", ".["}, "name\nAlice\n", 4, "table: query:")
	})
	t.Run("evaluation error", func(t *testing.T) {
		requireFailure(t, []string{"--null-input", "--mode", "csv", "keys"}, "", 5, "table: evaluation:")
	})
	t.Run("conversion error exits 6", func(t *testing.T) {
		requireFailure(t, []string{"--null-input", "--mode", "csv", `"x" | tonumber`}, "", 6, "table: conversion:")
	})
}

func TestRunUsageErrors(t *testing.T) {
	requireFailure(t, nil, "", 2, "table: usage: missing query")
	requireFailure(t, []string{"--mode", "xml", "."}, "", 2, "table: usage: invalid value \"xml\" for flag -mode")
	requireFailure(t, []string{"--limit", "-1", "."}, "", 2, "table: usage: invalid value \"-1\" for flag -limit: limit must not be negative")
	requireFailure(t, []string{"--limit", "0", "."}, "", 2, "table: usage: invalid value \"0\" for flag -limit: limit must be greater than zero")
	requireFailure(t, []string{"--mode"}, "", 2, "table: usage: flag needs an argument")
	requireFailure(t, []string{"--output", "csv", "--compact", "."}, "", 2, "table: usage: --compact, --raw-output, and --sort-keys require JSON output")
	requireFailure(t, []string{"--mode", "csv", "--column", "name", "."}, "", 2, "table: usage: --column and --output-header require CSV or TSV output")
	requireFailure(t, []string{"--mode", "csv", "--output-header", "present", "."}, "", 2, "table: usage: --column and --output-header require CSV or TSV output")
}

func TestRunHelpAndVersion(t *testing.T) {
	stdout, stderr, status := runCLI([]string{"--help"}, "")
	if status != 0 || stderr != "" || !strings.HasPrefix(stdout, "usage: table [options] QUERY [FILE]") {
		t.Fatalf("help = status %d, stdout %q, stderr %q", status, stdout, stderr)
	}
	requireRun(t, []string{"--version"}, "", "table 0.2.0\n")
}

func TestRunJSONOptions(t *testing.T) {
	requireRun(t, []string{"--mode", "csv", "--raw-output", ".[] | .name"}, "name,age\nAlice,30\nBob,20\n", "Alice\nBob\n")
	requireRun(t, []string{"--mode", "csv", "--sort-keys", "--compact", ".[0]"}, "name,age\nAlice,30\n", "{\"age\":\"30\",\"name\":\"Alice\"}\n")
}

func TestRunZeroResults(t *testing.T) {
	requireRun(t, []string{"--mode", "csv", "empty"}, "name\nAlice\n", "")
}

func TestRunNullInput(t *testing.T) {
	requireRun(t, []string{"--null-input", "--mode", "csv", "."}, "", "null\n")
	_, stderr := requireFailure(t, []string{"--null-input", "."}, "", 3, "table: mode: mode auto requires a file extension")
	if !strings.Contains(stderr, "--mode csv") {
		t.Fatalf("stderr = %q, want a remediation", stderr)
	}
}

func TestRunInputErrors(t *testing.T) {
	requireFailure(t, []string{"--mode", "csv", "."}, "a,b\n\"unterminated\n", 3, "table: input: unterminated-quoted-field")
	requireFailure(t, []string{"--mode", "csv", "."}, "a,b\n1,2\n\"bad\"x,3\n", 3, "table: input: invalid-quote")
}

func TestRunHeaderOnlyTable(t *testing.T) {
	requireRun(t, []string{"--mode", "csv", "--output", "csv", "."}, "name,age\n", "name,age\n")
}

type failingWriter struct{}

func (failingWriter) Write([]byte) (int, error) { return 0, errors.New("write failed") }

func TestRunOutputWriteError(t *testing.T) {
	var stderr bytes.Buffer
	status := run([]string{"--mode", "csv", "."}, strings.NewReader("name\nAlice\n"), failingWriter{}, &stderr)
	if status != 7 {
		t.Fatalf("status = %d, want 7 (stderr %q)", status, stderr.String())
	}
	if !strings.HasPrefix(stderr.String(), "table: output: cannot write output") {
		t.Fatalf("stderr = %q", stderr.String())
	}
}

func TestRunHelpAndVersionWriteErrors(t *testing.T) {
	for _, flag := range []string{"--help", "--version"} {
		t.Run(flag, func(t *testing.T) {
			var stderr bytes.Buffer
			status := run([]string{flag}, strings.NewReader(""), failingWriter{}, &stderr)
			if status != 7 || !strings.Contains(stderr.String(), "cannot write output") {
				t.Fatalf("status = %d, stderr = %q", status, stderr.String())
			}
		})
	}
}

// TestCLIRegressionCorpus replays the checked-in CLI cases.
func TestCLIRegressionCorpus(t *testing.T) {
	const root = "tests/fixtures/regression"
	entries, err := os.ReadDir(root)
	if err != nil {
		t.Fatalf("read corpus %s: %v", root, err)
	}
	ran := 0
	for _, entry := range entries {
		if !entry.IsDir() {
			t.Fatalf("unexpected corpus entry %s", entry.Name())
		}
		ran++
		t.Run(entry.Name(), func(t *testing.T) {
			dir := filepath.Join(root, entry.Name())
			read := func(name string) []byte {
				t.Helper()
				data, err := os.ReadFile(filepath.Join(dir, name))
				if err != nil {
					t.Fatalf("read %s: %v", name, err)
				}
				return data
			}
			var metadata struct {
				Args []string `json:"args"`
			}
			if err := json.Unmarshal(read("case.json"), &metadata); err != nil {
				t.Fatalf("decode case.json: %v", err)
			}
			wantStatus, err := strconv.Atoi(strings.TrimSpace(string(read("status.expected"))))
			if err != nil {
				t.Fatalf("parse status.expected: %v", err)
			}
			var stdout, stderr bytes.Buffer
			status := run(metadata.Args, bytes.NewReader(read("stdin")), &stdout, &stderr)
			if status != wantStatus {
				t.Errorf("status = %d, want %d (stderr %q)", status, wantStatus, stderr.String())
			}
			if want := read("stdout.expected"); !bytes.Equal(stdout.Bytes(), want) {
				t.Errorf("stdout = %q, want %q", stdout.Bytes(), want)
			}
			if want := strings.TrimSuffix(string(read("stderr.expected")), "\n"); !strings.HasPrefix(stderr.String(), want) {
				t.Errorf("stderr = %q, want prefix %q", stderr.String(), want)
			}
		})
	}
	if ran == 0 {
		t.Fatalf("no corpus cases found under %s", root)
	}
}
