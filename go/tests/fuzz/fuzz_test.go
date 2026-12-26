package fuzz

import (
	"bytes"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"testing"

	table "github.com/davidson-nathan/table/go"
)

const maxFuzzInput = 1 << 20

type seed struct {
	name string
	mode table.Mode
	data []byte
}

type replayResult struct {
	table            *table.Table
	tree             *table.SourceTree
	output           []byte
	errText          string
	identityFailure  bool
	roundtripFailure bool
}

func FuzzLexer(f *testing.F) {
	seeds, err := readSeeds("lexer")
	if err != nil {
		f.Fatalf("load lexer seeds: %v", err)
	}
	for _, item := range seeds {
		f.Add(uint8(item.mode), item.data)
	}
	f.Fuzz(func(t *testing.T, modeValue uint8, data []byte) {
		if len(data) > maxFuzzInput {
			return
		}
		options := boundedOptions(modeValue, false, 0)
		parsed, parseErr := table.Parse(data, options)
		tree, err := table.ParseLossless(data, options)
		if err == nil {
			if !identityMatches(tree, data) {
				t.Fatal("lossless parse did not preserve source identity")
			}
			if parseErr == nil && !parsed.EqualFull(tree.Table()) {
				t.Fatal("AST and lossless parsing produced different tables")
			}
		}
	})
}

func FuzzParser(f *testing.F) {
	seeds, err := readSeeds("parser")
	if err != nil {
		f.Fatalf("load parser seeds: %v", err)
	}
	for _, item := range seeds {
		f.Add(uint8(item.mode), false, uint8(0), item.data)
	}
	f.Fuzz(func(t *testing.T, modeValue uint8, header bool, raggedValue uint8, data []byte) {
		if len(data) > maxFuzzInput {
			return
		}
		options := boundedOptions(modeValue, header, raggedValue)
		parsed, parseErr := table.Parse(data, options)
		tree, err := table.ParseLossless(data, options)
		if err == nil {
			if !identityMatches(tree, data) {
				t.Fatal("lossless parse did not preserve source identity")
			}
			if parseErr == nil && !parsed.EqualFull(tree.Table()) {
				t.Fatal("AST and lossless parsing produced different tables")
			}
		}
	})
}

func FuzzMarshal(f *testing.F) {
	seeds, err := readSeeds("marshal")
	if err != nil {
		f.Fatalf("load marshal seeds: %v", err)
	}
	for _, item := range seeds {
		f.Add(uint8(item.mode), false, uint8(2), item.data)
	}
	f.Fuzz(func(t *testing.T, modeValue uint8, header bool, raggedValue uint8, data []byte) {
		if len(data) > maxFuzzInput {
			return
		}
		options := boundedOptions(modeValue, header, raggedValue)
		value := runMarshal(data, options)
		if value.table == nil {
			return
		}
		if value.roundtripFailure {
			t.Fatalf("canonical roundtrip failed")
		}
		if value.errText != "" {
			return
		}
		reparsed, err := table.Parse(value.output, options)
		if err != nil || !value.table.EqualFormat(reparsed) {
			t.Fatalf("canonical output did not reparse: %v", err)
		}
		reencoded, err := reparsed.CanonicalBytes(options.Limits)
		if err != nil || !bytes.Equal(value.output, reencoded) {
			t.Fatalf("canonical output was not idempotent: %v", err)
		}
	})
}

func TestReplayCommittedFuzzSeeds(t *testing.T) {
	for _, root := range []string{"lexer", "parser", "marshal"} {
		root := root
		t.Run(root, func(t *testing.T) {
			seeds, err := readSeeds(root)
			if err != nil {
				t.Fatal(err)
			}
			if len(seeds) == 0 {
				t.Fatal("shared fuzz root has no committed seed")
			}
			for _, item := range seeds {
				item := item
				t.Run(item.name, func(t *testing.T) {
					for header := 0; header < 2; header++ {
						for ragged := uint8(0); ragged < 3; ragged++ {
							options := boundedOptions(uint8(item.mode), header == 1, ragged)
							first := replay(root, item.data, options)
							second := replay(root, item.data, options)
							if !sameReplay(first, second) {
								t.Fatal("replaying the same shared input produced different results")
							}
							if first.identityFailure || first.roundtripFailure {
								t.Fatal("committed fuzz seed violated identity or canonical roundtrip")
							}
						}
					}
				})
			}
		})
	}
}

func readSeeds(root string) ([]seed, error) {
	directory := filepath.Join("..", "..", "..", "tests", "fixtures", "fuzz", root)
	entries, err := os.ReadDir(directory)
	if err != nil {
		return nil, err
	}
	files := make([]string, 0, len(entries))
	for _, entry := range entries {
		if entry.IsDir() || !entry.Type().IsRegular() {
			return nil, fmt.Errorf("fuzz seed root contains a nested or non-regular entry")
		}
		files = append(files, entry.Name())
	}
	sort.Strings(files)
	seeds := make([]seed, 0, len(files))
	for _, name := range files {
		data, err := os.ReadFile(filepath.Join(directory, name))
		if err != nil {
			return nil, err
		}
		if len(data) > maxFuzzInput {
			return nil, fmt.Errorf("shared fuzz seed exceeds its bounded replay size")
		}
		mode := table.ModeCsv
		if strings.HasSuffix(name, ".tsv") {
			mode = table.ModeTsv
		} else if !strings.HasSuffix(name, ".csv") {
			return nil, fmt.Errorf("shared fuzz seed has an unknown extension")
		}
		seeds = append(seeds, seed{name: name, mode: mode, data: data})
	}
	return seeds, nil
}

func boundedOptions(modeValue uint8, header bool, raggedValue uint8) table.Options {
	options := table.DefaultOptions()
	if modeValue%2 == 1 {
		options.Mode = table.ModeTsv
	}
	if header {
		options.Header = table.HeaderPresent
	}
	switch raggedValue % 3 {
	case 1:
		options.Ragged = table.RaggedPadEmpty
	case 2:
		options.Ragged = table.RaggedTruncate
	}
	options.Limits = table.Limits{
		MaxInputBytes:           maxFuzzInput,
		MaxRecords:              4096,
		MaxDataRows:             4096,
		MaxFieldsPerRecord:      1024,
		MaxTotalFields:          16384,
		MaxColumns:              1024,
		MaxHeaderBytes:          1 << 16,
		MaxCellBytes:            1 << 16,
		MaxTotalCellBytes:       maxFuzzInput,
		MaxRetainedSourceBytes:  maxFuzzInput,
		MaxSyntaxMetadataUnits:  maxFuzzInput,
		MaxDiagnostics:          1,
		MaxDiagnosticBytes:      4096,
		MaxCanonicalOutputBytes: maxFuzzInput,
	}
	return options
}

func replay(root string, data []byte, options table.Options) replayResult {
	switch root {
	case "lexer":
		return runLexer(data, options)
	case "parser":
		return runParser(data, options)
	default:
		return runMarshal(data, options)
	}
}

func runLexer(data []byte, options table.Options) replayResult {
	tbl, err := table.Parse(data, options)
	if err != nil {
		return replayResult{errText: errorSignature(err)}
	}
	canonical, err := table.Marshal(tbl, options)
	if err != nil {
		return replayResult{table: tbl, errText: errorSignature(err), roundtripFailure: !canonicalOutputLimit(err)}
	}
	tree, err := table.ParseLossless(data, options)
	if err != nil {
		return replayResult{table: tbl, output: canonical, errText: errorSignature(err)}
	}
	return replayResult{table: tbl, tree: tree, output: canonical, identityFailure: !identityMatches(tree, data) || !tbl.EqualFull(tree.Table())}
}

func canonicalOutputLimit(err error) bool {
	var diagnostic *table.Error
	if !errors.As(err, &diagnostic) || diagnostic.Category() != table.CategoryResourceLimit {
		return false
	}
	limit, ok := diagnostic.Limit()
	return ok && limit == "max_canonical_output_bytes"
}

func runParser(data []byte, options table.Options) replayResult {
	tbl, err := table.Parse(data, options)
	if err != nil {
		return replayResult{errText: errorSignature(err)}
	}
	tree, err := table.ParseLossless(data, options)
	if err != nil {
		return replayResult{table: tbl, errText: errorSignature(err)}
	}
	identityFailure := !identityMatches(tree, data) || !tbl.EqualFull(tree.Table())
	canonical, err := tbl.CanonicalBytes(options.Limits)
	if err != nil {
		return replayResult{table: tbl, tree: tree, errText: errorSignature(err), identityFailure: identityFailure}
	}
	return replayResult{table: tbl, tree: tree, output: canonical, identityFailure: identityFailure}
}

func runMarshal(data []byte, options table.Options) replayResult {
	tbl, err := table.Parse(data, options)
	if err != nil {
		return replayResult{errText: errorSignature(err)}
	}
	canonical, err := table.Marshal(tbl, options)
	if err != nil {
		return replayResult{table: tbl, errText: errorSignature(err), roundtripFailure: !canonicalOutputLimit(err)}
	}
	reparsed, err := table.Parse(canonical, options)
	if err != nil || !tbl.EqualFormat(reparsed) {
		return replayResult{table: tbl, output: canonical, errText: errorSignature(err), roundtripFailure: true}
	}
	reencoded, err := reparsed.CanonicalBytes(options.Limits)
	if err != nil || !bytes.Equal(canonical, reencoded) {
		return replayResult{table: tbl, output: canonical, errText: errorSignature(err), roundtripFailure: true}
	}
	return replayResult{table: tbl, output: canonical}
}

func sameReplay(left, right replayResult) bool {
	if left.errText != right.errText || left.identityFailure != right.identityFailure || left.roundtripFailure != right.roundtripFailure || !bytes.Equal(left.output, right.output) {
		return false
	}
	if left.table == nil || right.table == nil {
		if left.table != right.table {
			return false
		}
	} else if !left.table.EqualFull(right.table) {
		return false
	}
	if left.tree == nil || right.tree == nil {
		return left.tree == right.tree
	}
	return sourceTreesEqual(left.tree, right.tree)
}

func identityMatches(tree *table.SourceTree, source []byte) bool {
	return tree != nil && tree.SourceLength() == int64(len(source)) && bytes.Equal(tree.IdentityBytes(), source)
}

func sourceTreesEqual(left, right *table.SourceTree) bool {
	if left == nil || right == nil {
		return left == right
	}
	if left.HasBOM() != right.HasBOM() || left.SourceLength() != right.SourceLength() || !bytes.Equal(left.IdentityBytes(), right.IdentityBytes()) || !left.Table().EqualFull(right.Table()) {
		return false
	}
	for record := 0; ; record++ {
		leftRecord, leftOK := left.RecordSpan(record)
		rightRecord, rightOK := right.RecordSpan(record)
		if leftOK != rightOK || leftRecord != rightRecord {
			return false
		}
		if !leftOK {
			break
		}
		for field := 0; ; field++ {
			leftField, leftFieldOK := left.FieldSpan(record, field)
			rightField, rightFieldOK := right.FieldSpan(record, field)
			if leftFieldOK != rightFieldOK || leftField != rightField {
				return false
			}
			if !leftFieldOK {
				break
			}
		}
	}
	semantic := left.Table()
	for row := 0; row < semantic.RowCount(); row++ {
		width, ok := semantic.RowWidth(row)
		if !ok {
			return false
		}
		for column := 0; column < width; column++ {
			leftCell, leftOK := left.CellSpan(row, column)
			rightCell, rightOK := right.CellSpan(row, column)
			if leftOK != rightOK || leftCell != rightCell {
				return false
			}
		}
	}
	return true
}

func errorSignature(err error) string {
	if err == nil {
		return ""
	}
	var diagnostic *table.Error
	if !errors.As(err, &diagnostic) {
		return fmt.Sprintf("%T", err)
	}
	position, hasPosition := diagnostic.Position()
	record, hasRecord := diagnostic.Record()
	field, hasField := diagnostic.Field()
	limit, hasLimit := diagnostic.Limit()
	expectedWidth, hasExpectedWidth := diagnostic.ExpectedWidth()
	actualWidth, hasActualWidth := diagnostic.ActualWidth()
	first, hasFirst := diagnostic.FirstOccurrence()
	expected, hasExpected := diagnostic.Expected()
	actual, hasActual := diagnostic.Actual()
	return fmt.Sprintf("%s|%#v|%t|%d|%t|%d|%t|%s|%t|%d|%d|%t|%#v|%t|%s|%t|%s|%t", diagnostic.Category(), position, hasPosition, record, hasRecord, field, hasField, limit, hasLimit, expectedWidth, actualWidth, hasExpectedWidth && hasActualWidth, first, hasFirst, expected, hasExpected, actual, hasActual)
}
