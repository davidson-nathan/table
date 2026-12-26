package spec

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"reflect"
	"sort"
	"strconv"
	"strings"
	"testing"
	"unicode/utf8"

	table "github.com/davidson-nathan/table/go"
)

var modes = []string{"csv", "tsv"}
var categories = []string{"valid", "invalid", "canonical", "limits"}

type fixture struct {
	mode       string
	category   string
	stem       string
	relative   string
	source     string
	companions map[string]string
}

type caseOptions struct {
	input string
	opts  table.Options
}

type expectedValues struct {
	mode        string
	header      bool
	columns     []string
	rows        [][]string
	policy      string
	synthesized []table.SynthesizedCell
	discarded   []table.DiscardedField
}

type jsonObject struct {
	keys   []string
	values map[string]any
}

func TestSpecificationFixtures(t *testing.T) {
	root := filepath.Join("..", "..", "..", "tests", "fixtures", "spec")
	fixtures, err := discoverFixtures(root)
	if err != nil {
		t.Fatal(err)
	}
	executed := make(map[string]int, len(fixtures))
	for _, current := range fixtures {
		current := current
		t.Run(current.relative, func(t *testing.T) {
			executed[current.relative]++
			defer func() {
				if t.Skipped() {
					executed[current.relative] = 0
				}
			}()
			runFixture(t, root, current)
		})
	}
	for _, current := range fixtures {
		if executed[current.relative] != 1 {
			t.Errorf("fixture %s executed %d times", current.relative, executed[current.relative])
		}
	}
}

func TestDiscoveryRejectsFixtureDrift(t *testing.T) {
	mutations := map[string]func(string) error{
		"extra mode": func(root string) error { return os.Mkdir(filepath.Join(root, "other"), 0700) },
		"extension mismatch": func(root string) error {
			return os.WriteFile(filepath.Join(root, "csv", "valid", "wrong.tsv"), nil, 0600)
		},
		"orphan companion": func(root string) error {
			return os.WriteFile(filepath.Join(root, "csv", "valid", "orphan.options"), []byte("x"), 0600)
		},
		"unknown companion": func(root string) error {
			return os.WriteFile(filepath.Join(root, "csv", "valid", "case.notes"), []byte("x"), 0600)
		},
		"missing companion": func(root string) error {
			return os.Remove(filepath.Join(root, "csv", "valid", "case.expected.output"))
		},
		"inapplicable companion": func(root string) error {
			return os.WriteFile(filepath.Join(root, "csv", "invalid", "case.expected.values"), []byte("x"), 0600)
		},
	}
	for name, mutate := range mutations {
		t.Run(name, func(t *testing.T) {
			root := filepath.Join(t.TempDir(), "spec")
			if err := createDiscoveryFixtureTree(root); err != nil {
				t.Fatal(err)
			}
			if err := mutate(root); err != nil {
				t.Fatal(err)
			}
			if _, err := discoverFixtures(root); err == nil {
				t.Fatal("fixture drift was accepted")
			}
		})
	}
}

func TestStructuredCompanionsRejectDuplicateKeysAndBadUnicode(t *testing.T) {
	for _, raw := range [][]byte{
		[]byte(`{"policy":"error","policy":"error"}`),
		[]byte(`"\uD800"`),
		[]byte(`"\uDC00"`),
		[]byte("\"bad\xff\""),
	} {
		if _, err := parseJSONPayload(raw); err == nil {
			t.Fatalf("invalid structured payload was accepted: %q", raw)
		}
	}
}

func TestExpectedValuesRejectInconsistentRaggedMetadata(t *testing.T) {
	valid := "table\t/mode\t\"csv\"\ntable\t/header_present\tfalse\ntable\t/columns\t[]\ntable\t/rows/0\t[\"x\",\"\"]\ntable\t/ragged\t{\"policy\":\"pad-empty\",\"synthesized\":[{\"row\":0,\"column\":1}],\"discarded\":[]}\n"
	if _, err := parseExpectedValues([]byte(valid)); err != nil {
		t.Fatalf("valid ragged metadata was rejected: %v", err)
	}
	for _, invalid := range []string{
		strings.Replace(valid, "\"policy\":\"pad-empty\"", "\"policy\":\"error\"", 1),
		strings.Replace(valid, "\"column\":1", "\"column\":0", 1),
		strings.Replace(valid, "[\"x\",\"\"]", "[\"x\",\"value\"]", 1),
	} {
		if _, err := parseExpectedValues([]byte(invalid)); err == nil {
			t.Fatalf("inconsistent ragged metadata was accepted: %s", invalid)
		}
	}
}

func discoverFixtures(root string) ([]fixture, error) {
	modeEntries, err := os.ReadDir(root)
	if err != nil {
		return nil, fmt.Errorf("read fixture root: %w", err)
	}
	if err := exactDirectories(modeEntries, modes, "mode"); err != nil {
		return nil, err
	}
	fixtures := make([]fixture, 0)
	for _, mode := range modes {
		modePath := filepath.Join(root, mode)
		categoryEntries, err := os.ReadDir(modePath)
		if err != nil {
			return nil, fmt.Errorf("read %s: %w", mode, err)
		}
		if err := exactDirectories(categoryEntries, categories, "category in "+mode); err != nil {
			return nil, err
		}
		for _, category := range categories {
			categoryPath := filepath.Join(modePath, category)
			entries, err := os.ReadDir(categoryPath)
			if err != nil {
				return nil, fmt.Errorf("read %s/%s: %w", mode, category, err)
			}
			found, err := discoverCategory(categoryPath, mode, category, entries)
			if err != nil {
				return nil, err
			}
			if len(found) == 0 {
				return nil, fmt.Errorf("fixture category %s/%s has no source cases", mode, category)
			}
			fixtures = append(fixtures, found...)
		}
	}
	sort.Slice(fixtures, func(i, j int) bool {
		return bytes.Compare([]byte(fixtures[i].relative), []byte(fixtures[j].relative)) < 0
	})
	return fixtures, nil
}

func exactDirectories(entries []os.DirEntry, required []string, label string) error {
	required = append([]string{}, required...)
	sort.Strings(required)
	if len(entries) != len(required) {
		return fmt.Errorf("%s directories differ: got %d entries, want %d", label, len(entries), len(required))
	}
	for index, name := range required {
		if !entries[index].IsDir() || entries[index].Name() != name {
			return fmt.Errorf("unexpected %s directory entry %q", label, entries[index].Name())
		}
	}
	return nil
}

func discoverCategory(directory, mode, category string, entries []os.DirEntry) ([]fixture, error) {
	extension := "." + mode
	sources := make(map[string]string)
	companions := make(map[string]map[string]string)
	for _, entry := range entries {
		name := entry.Name()
		if entry.IsDir() || !entry.Type().IsRegular() {
			return nil, fmt.Errorf("unexpected nested or non-regular entry %s/%s", directory, name)
		}
		if strings.HasSuffix(name, ".csv") || strings.HasSuffix(name, ".tsv") {
			sourceExtension := filepath.Ext(name)
			stem := strings.TrimSuffix(name, sourceExtension)
			if sourceExtension != extension {
				return nil, fmt.Errorf("source extension mismatch at %s/%s", directory, name)
			}
			if stem == "" {
				return nil, fmt.Errorf("empty source stem at %s/%s", directory, name)
			}
			if _, exists := sources[stem]; exists {
				return nil, fmt.Errorf("duplicate source stem %q in %s", stem, directory)
			}
			sources[stem] = filepath.Join(directory, name)
			continue
		}
		suffix, stem, ok := companionName(name)
		if !ok || stem == "" {
			return nil, fmt.Errorf("unrecognized companion entry %s/%s", directory, name)
		}
		bySuffix := companions[stem]
		if bySuffix == nil {
			bySuffix = make(map[string]string)
			companions[stem] = bySuffix
		}
		if _, exists := bySuffix[suffix]; exists {
			return nil, fmt.Errorf("duplicate companion %s/%s", directory, name)
		}
		bySuffix[suffix] = filepath.Join(directory, name)
	}
	for stem := range companions {
		if _, exists := sources[stem]; !exists {
			return nil, fmt.Errorf("orphan companion stem %q in %s", stem, directory)
		}
	}
	required := requiredCompanions(category)
	result := make([]fixture, 0, len(sources))
	for stem, source := range sources {
		attached := companions[stem]
		for suffix := range attached {
			if !contains(required, suffix) {
				return nil, fmt.Errorf("inapplicable companion %s for %s/%s/%s", suffix, mode, category, stem)
			}
		}
		for _, suffix := range required {
			if _, exists := attached[suffix]; !exists {
				return nil, fmt.Errorf("missing companion %s for %s/%s/%s", suffix, mode, category, stem)
			}
		}
		relative := filepath.ToSlash(filepath.Join(mode, category, filepath.Base(source)))
		result = append(result, fixture{mode: mode, category: category, stem: stem, relative: relative, source: source, companions: attached})
	}
	return result, nil
}

func companionName(name string) (string, string, bool) {
	suffixes := []string{".expected.values", ".expected.error", ".expected.output", ".options", ".limits"}
	for _, suffix := range suffixes {
		if strings.HasSuffix(name, suffix) {
			return suffix, strings.TrimSuffix(name, suffix), true
		}
	}
	return "", "", false
}

func requiredCompanions(category string) []string {
	switch category {
	case "valid", "canonical":
		return []string{".options", ".expected.values", ".expected.output"}
	case "invalid":
		return []string{".options", ".expected.error"}
	case "limits":
		return []string{".options", ".limits", ".expected.error"}
	default:
		return nil
	}
}

func contains(values []string, target string) bool {
	for _, value := range values {
		if value == target {
			return true
		}
	}
	return false
}

func runFixture(t *testing.T, root string, current fixture) {
	t.Helper()
	source, err := os.ReadFile(current.source)
	if err != nil {
		t.Fatal(err)
	}
	optionsRaw, err := readCompanion(current.companions[".options"])
	if err != nil {
		t.Fatal(err)
	}
	options, err := parseOptions(optionsRaw, current)
	if err != nil {
		t.Fatal(err)
	}
	if current.category == "limits" {
		limitsRaw, err := readCompanion(current.companions[".limits"])
		if err != nil {
			t.Fatal(err)
		}
		limitName, limitValue, err := parseLimit(limitsRaw)
		if err != nil {
			t.Fatal(err)
		}
		expectedErrorRaw, err := readCompanion(current.companions[".expected.error"])
		if err != nil {
			t.Fatal(err)
		}
		expectedError, err := parseExpectedError(expectedErrorRaw)
		if err != nil {
			t.Fatal(err)
		}
		if expectedError["category"] != "resource-limit" || expectedError["limit"] != limitName {
			t.Fatalf("limits companion names %q but expected error names %q", limitName, expectedError["limit"])
		}
		setLimit(&options.opts.Limits, limitName, limitValue)
		lossless := limitName == "max_retained_source_bytes" || limitName == "max_syntax_metadata_units"
		tbl, tree, parseErr := parseFixtureInput(root, current, source, options, lossless)
		if parseErr != nil && (tbl != nil || tree != nil) {
			t.Fatal("failed fixture operation published a partial value")
		}
		if parseErr == nil && limitName == "max_canonical_output_bytes" {
			_, parseErr = tbl.CanonicalBytes(options.opts.Limits)
		}
		assertErrorValues(t, expectedError, parseErr)
		return
	}
	if current.category == "invalid" {
		expectedErrorRaw, err := readCompanion(current.companions[".expected.error"])
		if err != nil {
			t.Fatal(err)
		}
		expectedError, err := parseExpectedError(expectedErrorRaw)
		if err != nil {
			t.Fatal(err)
		}
		parsed, tree, parseErr := parseFixtureInput(root, current, source, options, false)
		if parseErr != nil && (parsed != nil || tree != nil) {
			t.Fatal("invalid fixture published a partial value")
		}
		assertErrorValues(t, expectedError, parseErr)
		return
	}
	expectedRaw, err := readCompanion(current.companions[".expected.values"])
	if err != nil {
		t.Fatal(err)
	}
	expected, err := parseExpectedValues(expectedRaw)
	if err != nil {
		t.Fatal(err)
	}
	expectedOutput, err := os.ReadFile(current.companions[".expected.output"])
	if err != nil {
		t.Fatal(err)
	}
	if err := validateExpectedOutput(expectedOutput); err != nil {
		t.Fatal(err)
	}
	tbl, _, parseErr := parseFixtureInput(root, current, source, options, false)
	if parseErr != nil {
		t.Fatalf("valid fixture parse failed: %v", parseErr)
	}
	assertExpectedValues(t, tbl, expected)
	identityTable, identityTree, err := parseFixtureInput(root, current, source, options, true)
	if err != nil {
		t.Fatalf("lossless fixture parse failed: %v", err)
	}
	if identityTree == nil || identityTree.SourceLength() != int64(len(source)) || !bytes.Equal(identityTree.IdentityBytes(), source) {
		t.Fatal("lossless fixture identity differs from the original source bytes")
	}
	if !tbl.EqualFull(identityTable) || !tbl.EqualFull(identityTree.Table()) {
		t.Fatal("lossless fixture parsing changed the semantic table")
	}
	canonical, err := tbl.CanonicalBytes(options.opts.Limits)
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(canonical, expectedOutput) {
		t.Fatalf("canonical bytes differ: got %q, want %q", canonical, expectedOutput)
	}
	reparseOptions := options.opts
	reparseOptions.Mode = tbl.Mode()
	reparsed, err := table.Parse(canonical, reparseOptions)
	if err != nil || !tbl.EqualFormat(reparsed) {
		t.Fatalf("canonical reparse differs from the source table: %v", err)
	}
	reencoded, err := reparsed.CanonicalBytes(options.opts.Limits)
	if err != nil || !bytes.Equal(canonical, reencoded) {
		t.Fatalf("canonical encoding is not idempotent: %v", err)
	}
	if current.category == "canonical" {
		assertCanonicalConsumer(t, current, options, expected, expectedOutput)
	}
}

func assertCanonicalConsumer(t *testing.T, current fixture, options caseOptions, expected expectedValues, expectedOutput []byte) {
	t.Helper()
	consumerOptions := options
	if consumerOptions.opts.Mode == table.ModeAuto && consumerOptions.input != "file" {
		if current.mode == "csv" {
			consumerOptions.opts.Mode = table.ModeCsv
		} else {
			consumerOptions.opts.Mode = table.ModeTsv
		}
	}
	var parsed *table.Table
	var err error
	if consumerOptions.input == "file" {
		path := filepath.Join(t.TempDir(), "canonical."+current.mode)
		if err := os.WriteFile(path, expectedOutput, 0600); err != nil {
			t.Fatal(err)
		}
		parsed, err = table.ParseFile(path, consumerOptions.opts)
	} else if consumerOptions.input == "reader" {
		parsed, err = table.ParseReader(bytes.NewReader(expectedOutput), consumerOptions.opts)
	} else {
		parsed, err = table.Parse(expectedOutput, consumerOptions.opts)
	}
	if err != nil {
		t.Fatalf("canonical fixture output did not parse: %v", err)
	}
	canonicalExpected := expected
	canonicalExpected.synthesized = []table.SynthesizedCell{}
	canonicalExpected.discarded = []table.DiscardedField{}
	assertExpectedValues(t, parsed, canonicalExpected)
	reencoded, err := parsed.CanonicalBytes(consumerOptions.opts.Limits)
	if err != nil {
		t.Fatalf("canonical consumer re-encode failed: %v", err)
	}
	if !bytes.Equal(reencoded, expectedOutput) {
		t.Fatalf("canonical consumer re-encode differs: got %q, want %q", reencoded, expectedOutput)
	}
}

func validateExpectedOutput(data []byte) error {
	if len(data) == 0 {
		return nil
	}
	if !utf8.Valid(data) || bytes.HasPrefix(data, []byte{0xef, 0xbb, 0xbf}) || bytes.Contains(data, []byte{'\r'}) || data[len(data)-1] != '\n' {
		return fmt.Errorf("expected canonical output has invalid byte properties")
	}
	return nil
}

func parseFixtureInput(root string, current fixture, source []byte, options caseOptions, lossless bool) (*table.Table, *table.SourceTree, error) {
	path := current.source
	if !filepath.IsAbs(path) {
		path = filepath.Clean(path)
	}
	if !strings.HasPrefix(path, filepath.Clean(root)+string(os.PathSeparator)) {
		path = filepath.Join(root, current.relative)
	}
	switch options.input {
	case "bytes":
		if lossless {
			tree, err := table.ParseLossless(source, options.opts)
			if err != nil {
				return nil, nil, err
			}
			return tree.Table(), tree, nil
		}
		tbl, err := table.Parse(source, options.opts)
		return tbl, nil, err
	case "reader":
		reader := bytes.NewReader(source)
		if lossless {
			tree, err := table.ParseReaderLossless(reader, options.opts)
			if err != nil {
				return nil, nil, err
			}
			return tree.Table(), tree, nil
		}
		tbl, err := table.ParseReader(reader, options.opts)
		return tbl, nil, err
	case "file":
		if lossless {
			tree, err := table.ParseFileLossless(path, options.opts)
			if err != nil {
				return nil, nil, err
			}
			return tree.Table(), tree, nil
		}
		tbl, err := table.ParseFile(path, options.opts)
		return tbl, nil, err
	default:
		return nil, nil, fmt.Errorf("unknown fixture input representation")
	}
}

func readCompanion(path string) ([]byte, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	if err := validateCompanionText(data); err != nil {
		return nil, fmt.Errorf("%s: %w", path, err)
	}
	return data, nil
}

func validateCompanionText(data []byte) error {
	if len(data) == 0 || !utf8.Valid(data) || bytes.HasPrefix(data, []byte{0xef, 0xbb, 0xbf}) || bytes.Contains(data, []byte{'\r'}) || data[len(data)-1] != '\n' || bytes.HasSuffix(data, []byte("\n\n")) {
		return fmt.Errorf("invalid companion byte encoding or line ending")
	}
	for _, line := range strings.Split(string(data[:len(data)-1]), "\n") {
		if line == "" || strings.TrimSpace(line) != line {
			return fmt.Errorf("blank or whitespace-padded companion line")
		}
	}
	return nil
}

func parseOptions(data []byte, current fixture) (caseOptions, error) {
	lines := strings.Split(string(data[:len(data)-1]), "\n")
	keys := []string{"input", "mode", "header", "ragged"}
	if len(lines) != len(keys) {
		return caseOptions{}, fmt.Errorf("options companion must contain four assignments")
	}
	values := make(map[string]string, len(keys))
	for index, key := range keys {
		prefix := key + "="
		if !strings.HasPrefix(lines[index], prefix) || strings.Count(lines[index], "=") != 1 {
			return caseOptions{}, fmt.Errorf("options assignment %d must be %s=value", index, key)
		}
		values[key] = strings.TrimPrefix(lines[index], prefix)
	}
	options := caseOptions{input: values["input"], opts: table.DefaultOptions()}
	switch options.input {
	case "bytes", "reader", "file":
	default:
		return caseOptions{}, fmt.Errorf("unknown input representation")
	}
	switch values["mode"] {
	case "csv":
		options.opts.Mode = table.ModeCsv
	case "tsv":
		options.opts.Mode = table.ModeTsv
	case "auto":
		if options.input != "file" {
			return caseOptions{}, fmt.Errorf("auto mode requires file input")
		}
		options.opts.Mode = table.ModeAuto
	default:
		return caseOptions{}, fmt.Errorf("unknown fixture mode")
	}
	switch values["header"] {
	case "present":
		options.opts.Header = table.HeaderPresent
	case "absent":
		options.opts.Header = table.HeaderAbsent
	default:
		return caseOptions{}, fmt.Errorf("unknown header option")
	}
	switch values["ragged"] {
	case "error":
		options.opts.Ragged = table.RaggedError
	case "pad-empty":
		options.opts.Ragged = table.RaggedPadEmpty
	case "truncate":
		options.opts.Ragged = table.RaggedTruncate
	default:
		return caseOptions{}, fmt.Errorf("unknown ragged option")
	}
	if options.input != "file" {
		if options.opts.Mode == table.ModeAuto || modeName(options.opts.Mode) != current.mode {
			return caseOptions{}, fmt.Errorf("byte and reader modes must match the containing source mode")
		}
	}
	return options, nil
}

func parseLimit(data []byte) (string, int64, error) {
	line := string(data[:len(data)-1])
	if strings.Count(line, "=") != 1 {
		return "", 0, fmt.Errorf("limits companion must contain one assignment")
	}
	parts := strings.SplitN(line, "=", 2)
	keys := []string{"max_input_bytes", "max_records", "max_data_rows", "max_fields_per_record", "max_total_fields", "max_columns", "max_header_bytes", "max_cell_bytes", "max_total_cell_bytes", "max_retained_source_bytes", "max_syntax_metadata_units", "max_diagnostics", "max_diagnostic_bytes", "max_canonical_output_bytes"}
	if !contains(keys, parts[0]) {
		return "", 0, fmt.Errorf("unknown limit name")
	}
	value, err := canonicalInteger(parts[1])
	if err != nil || value <= 0 {
		return "", 0, fmt.Errorf("limit value must be a positive canonical integer")
	}
	return parts[0], value, nil
}

func setLimit(limits *table.Limits, key string, value int64) {
	switch key {
	case "max_input_bytes":
		limits.MaxInputBytes = value
	case "max_records":
		limits.MaxRecords = value
	case "max_data_rows":
		limits.MaxDataRows = value
	case "max_fields_per_record":
		limits.MaxFieldsPerRecord = value
	case "max_total_fields":
		limits.MaxTotalFields = value
	case "max_columns":
		limits.MaxColumns = value
	case "max_header_bytes":
		limits.MaxHeaderBytes = value
	case "max_cell_bytes":
		limits.MaxCellBytes = value
	case "max_total_cell_bytes":
		limits.MaxTotalCellBytes = value
	case "max_retained_source_bytes":
		limits.MaxRetainedSourceBytes = value
	case "max_syntax_metadata_units":
		limits.MaxSyntaxMetadataUnits = value
	case "max_diagnostics":
		limits.MaxDiagnostics = value
	case "max_diagnostic_bytes":
		limits.MaxDiagnosticBytes = value
	case "max_canonical_output_bytes":
		limits.MaxCanonicalOutputBytes = value
	}
}

func parseExpectedValues(data []byte) (expectedValues, error) {
	lines := strings.Split(string(data[:len(data)-1]), "\n")
	if len(lines) < 4 {
		return expectedValues{}, fmt.Errorf("values companion has too few records")
	}
	result := expectedValues{columns: []string{}, rows: [][]string{}, synthesized: []table.SynthesizedCell{}, discarded: []table.DiscardedField{}}
	paths := []string{"/mode", "/header_present", "/columns"}
	index := 0
	for index < 3 {
		kind, path, payload, err := splitValueRecord(lines[index])
		if err != nil || kind != "table" || path != paths[index] {
			return expectedValues{}, fmt.Errorf("invalid values record at line %d", index+1)
		}
		value, err := parseJSONPayload([]byte(payload))
		if err != nil {
			return expectedValues{}, fmt.Errorf("invalid values payload at line %d: %w", index+1, err)
		}
		switch path {
		case "/mode":
			mode, ok := value.(string)
			if !ok || mode != "csv" && mode != "tsv" {
				return expectedValues{}, fmt.Errorf("invalid effective mode value")
			}
			result.mode = mode
		case "/header_present":
			header, ok := value.(bool)
			if !ok {
				return expectedValues{}, fmt.Errorf("invalid header state value")
			}
			result.header = header
		case "/columns":
			columns, ok := stringArray(value)
			if !ok {
				return expectedValues{}, fmt.Errorf("invalid columns array")
			}
			result.columns = columns
		}
		index++
	}
	mode := table.ModeCsv
	if result.mode == "tsv" {
		mode = table.ModeTsv
	}
	for index < len(lines) {
		kind, path, payload, err := splitValueRecord(lines[index])
		if err != nil || kind != "table" {
			return expectedValues{}, fmt.Errorf("invalid values record at line %d", index+1)
		}
		value, err := parseJSONPayload([]byte(payload))
		if err != nil {
			return expectedValues{}, fmt.Errorf("invalid values payload at line %d: %w", index+1, err)
		}
		if path == "/ragged" {
			if index != len(lines)-1 {
				return expectedValues{}, fmt.Errorf("ragged record must be last")
			}
			if err := parseRagged(value, &result); err != nil {
				return expectedValues{}, err
			}
			index++
			break
		}
		wantPath := fmt.Sprintf("/rows/%d", len(result.rows))
		if path != wantPath {
			return expectedValues{}, fmt.Errorf("row path %q, want %q", path, wantPath)
		}
		row, ok := stringArray(value)
		if !ok {
			return expectedValues{}, fmt.Errorf("invalid row array")
		}
		for _, cell := range row {
			if !validSemanticString(cell, mode) {
				return expectedValues{}, fmt.Errorf("row contains a value not representable in %s", result.mode)
			}
		}
		result.rows = append(result.rows, row)
		index++
	}
	if index != len(lines) || lines[len(lines)-1] == "" || result.policy == "" {
		return expectedValues{}, fmt.Errorf("values companion has trailing or missing records")
	}
	if result.mode == "" {
		return expectedValues{}, fmt.Errorf("missing mode record")
	}
	for _, name := range result.columns {
		if name == "" || !validSemanticString(name, mode) {
			return expectedValues{}, fmt.Errorf("invalid column name")
		}
	}
	if result.header {
		if len(result.columns) == 0 {
			return expectedValues{}, fmt.Errorf("header-present values require column names")
		}
		seen := make(map[string]struct{}, len(result.columns))
		for _, name := range result.columns {
			if _, exists := seen[name]; exists {
				return expectedValues{}, fmt.Errorf("duplicate expected column")
			}
			seen[name] = struct{}{}
		}
	} else if len(result.columns) != 0 {
		return expectedValues{}, fmt.Errorf("headerless values cannot expose columns")
	}
	columnCount := len(result.columns)
	if len(result.rows) > 0 {
		width := len(result.rows[0])
		if result.header {
			width = len(result.columns)
		} else {
			columnCount = width
		}
		for _, row := range result.rows {
			if len(row) != width {
				return expectedValues{}, fmt.Errorf("expected rows do not have one effective width")
			}
		}
	}
	if err := validateRaggedMetadata(result, columnCount); err != nil {
		return expectedValues{}, err
	}
	return result, nil
}

func splitValueRecord(line string) (string, string, string, error) {
	if strings.Count(line, "\t") != 2 {
		return "", "", "", fmt.Errorf("value line must contain exactly two tabs")
	}
	parts := strings.SplitN(line, "\t", 3)
	if parts[0] != "table" || parts[1] == "" || parts[2] == "" {
		return "", "", "", fmt.Errorf("invalid value line")
	}
	return parts[0], parts[1], parts[2], nil
}

func parseJSONPayload(raw []byte) (any, error) {
	if len(raw) == 0 || !utf8.Valid(raw) || !compactJSON(raw) || !validJSONStringEscapes(raw) {
		return nil, fmt.Errorf("payload is not compact scalar-safe JSON")
	}
	decoder := json.NewDecoder(bytes.NewReader(raw))
	decoder.UseNumber()
	value, err := decodeJSONValue(decoder)
	if err != nil {
		return nil, err
	}
	if _, err := decoder.Token(); err != io.EOF {
		return nil, fmt.Errorf("trailing JSON token")
	}
	return value, nil
}

func decodeJSONValue(decoder *json.Decoder) (any, error) {
	token, err := decoder.Token()
	if err != nil {
		return nil, err
	}
	if delimiter, ok := token.(json.Delim); ok {
		switch delimiter {
		case '{':
			object := jsonObject{keys: []string{}, values: map[string]any{}}
			for decoder.More() {
				keyToken, err := decoder.Token()
				if err != nil {
					return nil, err
				}
				key, ok := keyToken.(string)
				if !ok {
					return nil, fmt.Errorf("object key is not a string")
				}
				if _, exists := object.values[key]; exists {
					return nil, fmt.Errorf("duplicate JSON object key")
				}
				value, err := decodeJSONValue(decoder)
				if err != nil {
					return nil, err
				}
				object.keys = append(object.keys, key)
				object.values[key] = value
			}
			end, err := decoder.Token()
			if err != nil || end != json.Delim('}') {
				return nil, fmt.Errorf("unterminated JSON object")
			}
			return object, nil
		case '[':
			array := []any{}
			for decoder.More() {
				value, err := decodeJSONValue(decoder)
				if err != nil {
					return nil, err
				}
				array = append(array, value)
			}
			end, err := decoder.Token()
			if err != nil || end != json.Delim(']') {
				return nil, fmt.Errorf("unterminated JSON array")
			}
			return array, nil
		default:
			return nil, fmt.Errorf("unexpected JSON delimiter")
		}
	}
	switch value := token.(type) {
	case string, bool, json.Number:
		return value, nil
	case nil:
		return nil, nil
	default:
		return nil, fmt.Errorf("unsupported JSON value")
	}
}

func compactJSON(raw []byte) bool {
	inString := false
	escaped := false
	for _, value := range raw {
		if inString {
			if escaped {
				escaped = false
				continue
			}
			if value == '\\' {
				escaped = true
			} else if value == '"' {
				inString = false
			}
			continue
		}
		if value == '"' {
			inString = true
		} else if value == ' ' || value == '\t' || value == '\n' || value == '\r' {
			return false
		}
	}
	return !inString && !escaped
}

func validJSONStringEscapes(raw []byte) bool {
	for index := 0; index < len(raw); index++ {
		if raw[index] != '"' {
			continue
		}
		index++
		for index < len(raw) {
			if raw[index] == '"' {
				break
			}
			if raw[index] != '\\' {
				index++
				continue
			}
			if index+1 >= len(raw) {
				return false
			}
			if raw[index+1] != 'u' {
				index += 2
				continue
			}
			if index+6 > len(raw) {
				return false
			}
			unit, ok := unicodeEscape(raw[index+2 : index+6])
			if !ok {
				return false
			}
			index += 6
			if unit >= 0xd800 && unit <= 0xdbff {
				if index+6 > len(raw) || raw[index] != '\\' || raw[index+1] != 'u' {
					return false
				}
				low, ok := unicodeEscape(raw[index+2 : index+6])
				if !ok || low < 0xdc00 || low > 0xdfff {
					return false
				}
				index += 6
			} else if unit >= 0xdc00 && unit <= 0xdfff {
				return false
			}
		}
		if index >= len(raw) || raw[index] != '"' {
			return false
		}
	}
	return true
}

func unicodeEscape(raw []byte) (uint16, bool) {
	if len(raw) != 4 {
		return 0, false
	}
	value, err := strconv.ParseUint(string(raw), 16, 16)
	return uint16(value), err == nil
}

func stringArray(value any) ([]string, bool) {
	array, ok := value.([]any)
	if !ok {
		return nil, false
	}
	result := make([]string, len(array))
	for index, item := range array {
		value, ok := item.(string)
		if !ok {
			return nil, false
		}
		result[index] = value
	}
	return result, true
}

func parseRagged(value any, result *expectedValues) error {
	object, ok := value.(jsonObject)
	if !ok || !reflect.DeepEqual(object.keys, []string{"policy", "synthesized", "discarded"}) {
		return fmt.Errorf("ragged object has an invalid shape or member order")
	}
	policy, ok := object.values["policy"].(string)
	if !ok || policy != "error" && policy != "pad-empty" && policy != "truncate" {
		return fmt.Errorf("invalid ragged policy")
	}
	result.policy = policy
	synthesized, ok := object.values["synthesized"].([]any)
	if !ok {
		return fmt.Errorf("synthesized metadata is not an array")
	}
	for _, item := range synthesized {
		event, ok := item.(jsonObject)
		if !ok || !reflect.DeepEqual(event.keys, []string{"row", "column"}) {
			return fmt.Errorf("synthesized event has an invalid shape or member order")
		}
		row, okRow := nonnegativeCoordinate(event.values["row"])
		column, okColumn := nonnegativeCoordinate(event.values["column"])
		if !okRow || !okColumn {
			return fmt.Errorf("invalid synthesized coordinates")
		}
		result.synthesized = append(result.synthesized, table.SynthesizedCell{Row: row, Column: column})
	}
	discarded, ok := object.values["discarded"].([]any)
	if !ok {
		return fmt.Errorf("discarded metadata is not an array")
	}
	for _, item := range discarded {
		event, ok := item.(jsonObject)
		if !ok || !reflect.DeepEqual(event.keys, []string{"row", "column", "source_field"}) {
			return fmt.Errorf("discarded event has an invalid shape or member order")
		}
		row, okRow := nonnegativeCoordinate(event.values["row"])
		column, okColumn := nonnegativeCoordinate(event.values["column"])
		sourceField, okSource := nonnegativeCoordinate(event.values["source_field"])
		if !okRow || !okColumn || !okSource {
			return fmt.Errorf("invalid discarded coordinates")
		}
		result.discarded = append(result.discarded, table.DiscardedField{Row: row, Column: column, SourceField: sourceField})
	}
	return nil
}

func validateRaggedMetadata(result expectedValues, width int) error {
	if result.policy == "error" && (len(result.synthesized) != 0 || len(result.discarded) != 0) {
		return fmt.Errorf("strict ragged policy cannot contain recovery events")
	}
	if result.policy == "pad-empty" && len(result.discarded) != 0 || result.policy == "truncate" && len(result.synthesized) != 0 {
		return fmt.Errorf("ragged recovery metadata does not match its policy")
	}
	if result.policy != "pad-empty" && result.policy != "truncate" && result.policy != "error" {
		return fmt.Errorf("unknown ragged policy")
	}
	previousRow, previousColumn := -1, -1
	for _, event := range result.synthesized {
		if event.Row < 0 || event.Row >= len(result.rows) || event.Column < 0 || event.Column >= width || result.rows[event.Row][event.Column] != "" {
			return fmt.Errorf("synthesized event is outside the expected table")
		}
		if event.Row < previousRow || event.Row == previousRow && event.Column <= previousColumn {
			return fmt.Errorf("synthesized events are not in source encounter order")
		}
		previousRow, previousColumn = event.Row, event.Column
	}
	for row := 0; row < len(result.rows); row++ {
		first, last, count := -1, -1, 0
		for _, event := range result.synthesized {
			if event.Row == row {
				if first < 0 {
					first = event.Column
				}
				last = event.Column
				count++
			}
		}
		if count > 0 && (first == 0 || last-first+1 != count || last != width-1) {
			return fmt.Errorf("synthesized events are not a contiguous row suffix")
		}
	}
	previousRow, previousColumn = -1, -1
	for _, event := range result.discarded {
		if event.Row < 0 || event.Row >= len(result.rows) || event.Column < width || event.SourceField != event.Column {
			return fmt.Errorf("discarded event is outside the expected source suffix")
		}
		if event.Row < previousRow || event.Row == previousRow && event.Column <= previousColumn {
			return fmt.Errorf("discarded events are not in source encounter order")
		}
		previousRow, previousColumn = event.Row, event.Column
	}
	for row := 0; row < len(result.rows); row++ {
		first, last, count := -1, -1, 0
		for _, event := range result.discarded {
			if event.Row == row {
				if first < 0 {
					first = event.Column
				}
				last = event.Column
				count++
			}
		}
		if count > 0 && (first != width || last-first+1 != count) {
			return fmt.Errorf("discarded events are not a contiguous source suffix")
		}
	}
	return nil
}

func nonnegativeCoordinate(value any) (int, bool) {
	number, ok := value.(json.Number)
	if !ok {
		return 0, false
	}
	parsed, err := canonicalInteger(string(number))
	if err != nil || uint64(parsed) > uint64(^uint(0)>>1) {
		return 0, false
	}
	return int(parsed), true
}

func canonicalInteger(value string) (int64, error) {
	if value == "" || len(value) > 1 && value[0] == '0' {
		return 0, fmt.Errorf("noncanonical integer")
	}
	for _, character := range value {
		if character < '0' || character > '9' {
			return 0, fmt.Errorf("noncanonical integer")
		}
	}
	return strconv.ParseInt(value, 10, 64)
}

func validSemanticString(value string, mode table.Mode) bool {
	for _, character := range value {
		if character < 0x20 && character != '\n' && !(mode == table.ModeTsv && character == '\t') || character == 0x7f || character == '\r' {
			return false
		}
	}
	return true
}

func assertExpectedValues(t *testing.T, actual *table.Table, expected expectedValues) {
	t.Helper()
	columnCount := len(expected.columns)
	if !expected.header && len(expected.rows) > 0 {
		columnCount = len(expected.rows[0])
	}
	if modeName(actual.Mode()) != expected.mode || actual.HeaderPresent() != expected.header || actual.ColumnCount() != columnCount || !reflect.DeepEqual(actual.ColumnNames(), expected.columns) || actual.RowCount() != len(expected.rows) || policyName(actual.RaggedPolicy()) != expected.policy {
		t.Fatalf("table metadata differs from expected values")
	}
	for rowIndex, expectedRow := range expected.rows {
		actualRow, ok := actual.Row(rowIndex)
		if !ok || !reflect.DeepEqual(actualRow, expectedRow) {
			t.Fatalf("row %d = %#v, want %#v", rowIndex, actualRow, expectedRow)
		}
	}
	metadata := actual.RaggedMetadata()
	if !reflect.DeepEqual(metadata.Synthesized, expected.synthesized) || !reflect.DeepEqual(metadata.Discarded, expected.discarded) {
		t.Fatalf("ragged metadata differs: got %#v, %#v", metadata, expected)
	}
}

func modeName(mode table.Mode) string {
	if mode == table.ModeCsv {
		return "csv"
	}
	if mode == table.ModeTsv {
		return "tsv"
	}
	return "auto"
}

func policyName(policy table.RaggedPolicy) string {
	switch policy {
	case table.RaggedError:
		return "error"
	case table.RaggedPadEmpty:
		return "pad-empty"
	case table.RaggedTruncate:
		return "truncate"
	default:
		return ""
	}
}

func assertErrorValues(t *testing.T, expected map[string]string, actual error) {
	t.Helper()
	var diagnostic *table.Error
	if !errors.As(actual, &diagnostic) {
		t.Fatalf("result error = %v, want structured category %q", actual, expected["category"])
	}
	if string(diagnostic.Category()) != expected["category"] {
		t.Fatalf("error category = %q, want %q", diagnostic.Category(), expected["category"])
	}
	comparePosition(t, diagnostic, expected)
	compareOptionalInt(t, "record", expected, diagnostic.Record)
	compareOptionalInt(t, "field", expected, diagnostic.Field)
	compareOptionalString(t, "limit", expected, diagnostic.Limit)
	compareOptionalInt(t, "expected_width", expected, diagnostic.ExpectedWidth)
	compareOptionalInt(t, "actual_width", expected, diagnostic.ActualWidth)
	compareOptionalString(t, "expected", expected, diagnostic.Expected)
	compareOptionalString(t, "actual", expected, diagnostic.Actual)
	first, firstOK := diagnostic.FirstOccurrence()
	if expectedHas(expected, "first_byte_offset") {
		want := table.Position{ByteOffset: decimal(expected, "first_byte_offset"), ByteLength: decimal(expected, "first_byte_length"), Line: decimal(expected, "first_line"), Column: decimal(expected, "first_column")}
		if !firstOK || first != want {
			t.Fatalf("first occurrence = %#v, %t, want %#v", first, firstOK, want)
		}
	} else if firstOK {
		t.Fatalf("unexpected first occurrence position: %#v", first)
	}
}

func parseExpectedError(data []byte) (map[string]string, error) {
	lines := strings.Split(string(data[:len(data)-1]), "\n")
	values := make(map[string]string, len(lines))
	for _, line := range lines {
		if strings.Count(line, "=") != 1 {
			return nil, fmt.Errorf("error companion line must have one equals sign")
		}
		parts := strings.SplitN(line, "=", 2)
		if _, exists := values[parts[0]]; exists {
			return nil, fmt.Errorf("duplicate error companion key")
		}
		values[parts[0]] = parts[1]
	}
	if len(lines) == 0 || lines[0] != "category="+values["category"] {
		return nil, fmt.Errorf("error category must be the first assignment")
	}
	allowed := []string{"invalid-utf8", "invalid-quote", "unterminated-quoted-field", "invalid-control", "invalid-record", "invalid-header", "duplicate-column", "invalid-row-width", "resource-limit"}
	if !contains(allowed, values["category"]) {
		return nil, fmt.Errorf("unknown source error category")
	}
	for key := range values {
		if !contains([]string{"category", "byte_offset", "byte_length", "line", "column", "record", "field", "limit", "expected_width", "actual_width", "first_byte_offset", "first_byte_length", "first_line", "first_column", "expected", "actual"}, key) {
			return nil, fmt.Errorf("unknown expected error key %q", key)
		}
	}
	positionKeys := []string{"byte_offset", "byte_length", "line", "column"}
	hasPosition := false
	for _, key := range positionKeys {
		if _, exists := values[key]; exists {
			hasPosition = true
		}
	}
	requiresPosition := values["category"] != "resource-limit"
	if hasPosition && !allPresent(values, positionKeys) || requiresPosition && !hasPosition {
		return nil, fmt.Errorf("error companion has an incomplete or missing source position")
	}
	if expectedHas(values, "field") && !expectedHas(values, "record") || expectedHas(values, "record") && !hasPosition {
		return nil, fmt.Errorf("record and field indexes require a complete position")
	}
	if values["category"] == "invalid-header" && (!hasPosition || !expectedHas(values, "record") || values["record"] != "0" || !expectedHas(values, "field")) {
		return nil, fmt.Errorf("invalid-header expectation lacks required indexes")
	}
	if values["category"] == "duplicate-column" && (!hasPosition || !expectedHas(values, "record") || values["record"] != "0" || !expectedHas(values, "field") || !allPresent(values, []string{"first_byte_offset", "first_byte_length", "first_line", "first_column"})) {
		return nil, fmt.Errorf("duplicate-column expectation lacks occurrence positions")
	}
	if values["category"] == "invalid-row-width" {
		if !hasPosition || !expectedHas(values, "record") || !expectedHas(values, "expected_width") || !expectedHas(values, "actual_width") {
			return nil, fmt.Errorf("row-width expectation lacks required details")
		}
		expectedWidth, err1 := canonicalInteger(values["expected_width"])
		actualWidth, err2 := canonicalInteger(values["actual_width"])
		if err1 != nil || err2 != nil || expectedWidth == actualWidth {
			return nil, fmt.Errorf("invalid row-width detail")
		}
		if actualWidth > expectedWidth && (!expectedHas(values, "field") || values["field"] != values["expected_width"]) || actualWidth < expectedWidth && expectedHas(values, "field") {
			return nil, fmt.Errorf("row-width field detail is inconsistent")
		}
	}
	if values["category"] == "resource-limit" && !contains([]string{"max_input_bytes", "max_records", "max_data_rows", "max_fields_per_record", "max_total_fields", "max_columns", "max_header_bytes", "max_cell_bytes", "max_total_cell_bytes", "max_retained_source_bytes", "max_syntax_metadata_units", "max_diagnostics", "max_diagnostic_bytes", "max_canonical_output_bytes"}, values["limit"]) {
		return nil, fmt.Errorf("resource-limit expectation has no valid limit")
	}
	if expectedHas(values, "expected") != expectedHas(values, "actual") || expectedHas(values, "expected") && (!contains([]string{"delimiter", "double-quote", "LF", "CRLF", "EOF", "field", "record", "valid-utf8-scalar", "data"}, values["expected"]) || !contains([]string{"delimiter", "double-quote", "LF", "CRLF", "EOF", "field", "record", "valid-utf8-scalar", "data"}, values["actual"])) {
		return nil, fmt.Errorf("invalid expected and actual token detail")
	}
	for key, value := range values {
		switch key {
		case "category", "limit", "expected", "actual":
		default:
			if _, err := canonicalInteger(value); err != nil {
				return nil, fmt.Errorf("invalid decimal value for %s", key)
			}
		}
	}
	for _, key := range []string{"line", "column", "first_line", "first_column"} {
		if expectedHas(values, key) && decimal(values, key) < 1 {
			return nil, fmt.Errorf("%s must be positive", key)
		}
	}
	wantOrder := []string{"category"}
	if hasPosition {
		wantOrder = append(wantOrder, positionKeys...)
	}
	if expectedHas(values, "record") {
		wantOrder = append(wantOrder, "record")
	}
	if expectedHas(values, "field") {
		wantOrder = append(wantOrder, "field")
	}
	if expectedHas(values, "limit") {
		wantOrder = append(wantOrder, "limit")
	}
	if expectedHas(values, "expected_width") {
		wantOrder = append(wantOrder, "expected_width", "actual_width")
	}
	if expectedHas(values, "first_byte_offset") {
		wantOrder = append(wantOrder, "first_byte_offset", "first_byte_length", "first_line", "first_column")
	}
	if expectedHas(values, "expected") {
		wantOrder = append(wantOrder, "expected", "actual")
	}
	if len(lines) != len(wantOrder) {
		return nil, fmt.Errorf("error companion has missing or inapplicable details")
	}
	for index, key := range wantOrder {
		if !strings.HasPrefix(lines[index], key+"=") {
			return nil, fmt.Errorf("error companion key order is invalid")
		}
	}
	if values["category"] != "resource-limit" && expectedHas(values, "limit") || values["category"] != "invalid-row-width" && (expectedHas(values, "expected_width") || expectedHas(values, "actual_width")) || values["category"] != "duplicate-column" && (expectedHas(values, "first_byte_offset") || expectedHas(values, "first_byte_length") || expectedHas(values, "first_line") || expectedHas(values, "first_column")) {
		return nil, fmt.Errorf("inapplicable category details")
	}
	return values, nil
}

func comparePosition(t *testing.T, diagnostic *table.Error, expected map[string]string) {
	t.Helper()
	position, ok := diagnostic.Position()
	if expectedHas(expected, "byte_offset") {
		want := table.Position{ByteOffset: decimal(expected, "byte_offset"), ByteLength: decimal(expected, "byte_length"), Line: decimal(expected, "line"), Column: decimal(expected, "column")}
		if !ok || position != want {
			t.Fatalf("position = %#v, %t, want %#v", position, ok, want)
		}
	} else if ok {
		t.Fatalf("unexpected position: %#v", position)
	}
}

func compareOptionalInt(t *testing.T, key string, expected map[string]string, accessor func() (int, bool)) {
	t.Helper()
	value, ok := accessor()
	if expectedHas(expected, key) {
		parsed := decimal(expected, key)
		if !ok || int64(value) != parsed {
			t.Fatalf("%s = %d, %t, want %d", key, value, ok, parsed)
		}
	} else if ok {
		t.Fatalf("unexpected %s detail %d", key, value)
	}
}

func compareOptionalString(t *testing.T, key string, expected map[string]string, accessor func() (string, bool)) {
	t.Helper()
	value, ok := accessor()
	if expectedHas(expected, key) {
		if !ok || value != expected[key] {
			t.Fatalf("%s = %q, %t, want %q", key, value, ok, expected[key])
		}
	} else if ok {
		t.Fatalf("unexpected %s detail %q", key, value)
	}
}

func decimal(values map[string]string, key string) int64 {
	value, _ := strconv.ParseInt(values[key], 10, 64)
	return value
}

func expectedHas(values map[string]string, key string) bool {
	_, ok := values[key]
	return ok
}

func allPresent(values map[string]string, keys []string) bool {
	for _, key := range keys {
		if !expectedHas(values, key) {
			return false
		}
	}
	return true
}

func createDiscoveryFixtureTree(root string) error {
	for _, mode := range modes {
		for _, category := range categories {
			directory := filepath.Join(root, mode, category)
			if err := os.MkdirAll(directory, 0700); err != nil {
				return err
			}
			extension := "." + mode
			if err := os.WriteFile(filepath.Join(directory, "case"+extension), []byte("x\n"), 0600); err != nil {
				return err
			}
			for _, suffix := range requiredCompanions(category) {
				if err := os.WriteFile(filepath.Join(directory, "case"+suffix), []byte("x\n"), 0600); err != nil {
					return err
				}
			}
		}
	}
	return nil
}
