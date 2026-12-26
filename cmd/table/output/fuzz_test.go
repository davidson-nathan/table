package output

import (
	"encoding/json"
	"testing"

	"github.com/davidson-nathan/table/go"
	"table-cli/cmd/table/adapter"
	"table-cli/cmd/table/query"
)

func FuzzEncodeJSON(f *testing.F) {
	f.Add("")
	f.Add("plain")
	f.Add("quote\"slash\\newline\n")
	f.Add("\ufeffbom")
	f.Fuzz(func(t *testing.T, input string) {
		object := query.NewObject()
		object.Set("text", input)
		object.Set("size", float64(len(input)))
		values := []any{
			input,
			[]any{input, true, nil, float64(len(input))},
			object,
			[]any{},
		}
		options := []JSONOptions{{}, {Compact: true}, {SortKeys: true}}
		for _, value := range values {
			for _, opts := range options {
				data, err := EncodeJSON([]any{value}, opts)
				if err != nil {
					continue
				}
				if !json.Valid(data) {
					t.Fatalf("invalid JSON output: %q", data)
				}
			}
		}
	})
}

func FuzzNativeShape(f *testing.F) {
	f.Add("alpha", "beta")
	f.Add("", "")
	f.Add("a\tb", "c,d")
	f.Add("\ufefffirst", "second")
	f.Fuzz(func(t *testing.T, first, second string) {
		arrayRow := []any{first, second}
		shortRow := []any{first}
		objectRow := query.NewObject()
		objectRow.Set("a", first)
		objectRow.Set("b", second)

		headerEnvelope := query.NewObject()
		headerEnvelope.Set("header", true)
		headerEnvelope.Set("columns", []any{"a", "b"})
		headerEnvelope.Set("rows", []any{objectRow})

		plainEnvelope := query.NewObject()
		plainEnvelope.Set("header", false)
		plainEnvelope.Set("columns", []any{})
		plainEnvelope.Set("rows", []any{arrayRow})

		shapes := []any{
			[]any{},
			[]any{arrayRow},
			[]any{objectRow},
			[]any{arrayRow, shortRow},
			headerEnvelope,
			plainEnvelope,
		}
		columnLists := [][]string{nil, {"a"}, {"a", "b"}, {"a", "a"}}
		for _, shape := range shapes {
			for _, columns := range columnLists {
				for _, outputHeader := range []string{"auto", "present", "absent"} {
					for _, ragged := range []string{"error", "pad", "truncate"} {
						for _, mode := range []table.Mode{table.ModeCsv, table.ModeTsv} {
							_, _ = EncodeTable(shape, TableOptions{
								Target:       mode,
								OutputHeader: outputHeader,
								Columns:      columns,
								Ragged:       ragged,
								Source:       adapter.Metadata{},
							})
						}
					}
				}
			}
		}
	})
}
