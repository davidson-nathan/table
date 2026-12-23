package output

import (
	"math"
	"strings"
	"testing"

	"table-cli/cmd/table/config"
	"table-cli/cmd/table/query"
)

func object(pairs ...any) *query.Object {
	o := query.NewObject()
	for index := 0; index+1 < len(pairs); index += 2 {
		o.Set(pairs[index].(string), pairs[index+1])
	}
	return o
}

func encode(t *testing.T, results []any, opts JSONOptions) string {
	t.Helper()
	data, err := EncodeJSON(results, opts)
	if err != nil {
		t.Fatalf("EncodeJSON returned %v", err)
	}
	return string(data)
}

func TestEncodeJSONPrettyObject(t *testing.T) {
	got := encode(t, []any{object("b", "x", "a", float64(1))}, JSONOptions{})
	want := "{\n  \"b\": \"x\",\n  \"a\": 1\n}\n"
	if got != want {
		t.Fatalf("pretty JSON = %q, want %q", got, want)
	}
}

func TestEncodeJSONCompactObject(t *testing.T) {
	got := encode(t, []any{object("b", "x", "a", float64(1))}, JSONOptions{Compact: true})
	want := "{\"b\":\"x\",\"a\":1}\n"
	if got != want {
		t.Fatalf("compact JSON = %q, want %q", got, want)
	}
}

func TestEncodeJSONPrettyArray(t *testing.T) {
	got := encode(t, []any{[]any{float64(1), float64(2)}}, JSONOptions{})
	want := "[\n  1,\n  2\n]\n"
	if got != want {
		t.Fatalf("pretty array = %q, want %q", got, want)
	}
}

func TestEncodeJSONRawStrings(t *testing.T) {
	got := encode(t, []any{"hello", "world"}, JSONOptions{Raw: true})
	want := "hello\nworld\n"
	if got != want {
		t.Fatalf("raw strings = %q, want %q", got, want)
	}
}

func TestEncodeJSONRawKeepsNonStringsEncoded(t *testing.T) {
	got := encode(t, []any{"hi", float64(2), true}, JSONOptions{Raw: true, Compact: true})
	want := "hi\n2\ntrue\n"
	if got != want {
		t.Fatalf("mixed raw JSON = %q, want %q", got, want)
	}
}

func TestEncodeJSONRawPreservesEmbeddedNewlines(t *testing.T) {
	got := encode(t, []any{"a\nb"}, JSONOptions{Raw: true})
	want := "a\nb\n"
	if got != want {
		t.Fatalf("raw multiline string = %q, want %q", got, want)
	}
}

func TestEncodeJSONSortKeys(t *testing.T) {
	got := encode(t, []any{object("b", "x", "a", float64(1))}, JSONOptions{Compact: true, SortKeys: true})
	want := "{\"a\":1,\"b\":\"x\"}\n"
	if got != want {
		t.Fatalf("sorted JSON = %q, want %q", got, want)
	}
}

func TestEncodeJSONMultipleResults(t *testing.T) {
	got := encode(t, []any{float64(1), "two", true, nil}, JSONOptions{Compact: true})
	want := "1\n\"two\"\ntrue\nnull\n"
	if got != want {
		t.Fatalf("multiple results = %q, want %q", got, want)
	}
}

func TestEncodeJSONZeroResults(t *testing.T) {
	for _, results := range [][]any{nil, {}} {
		got := encode(t, results, JSONOptions{})
		if got != "" {
			t.Fatalf("zero results = %q, want no output", got)
		}
	}
}

func TestEncodeJSONOutputLimit(t *testing.T) {
	huge := strings.Repeat("a", int(JSONOutputLimit))
	for _, opts := range []JSONOptions{{}, {Raw: true}} {
		_, err := EncodeJSON([]any{huge}, opts)
		if err == nil {
			t.Fatalf("EncodeJSON with %d-byte string and options %+v succeeded, want a limit error", len(huge), opts)
		}
		if err.Code != config.ExitOutput {
			t.Fatalf("limit error status = %d, want %d", err.Code, config.ExitOutput)
		}
		if !strings.HasPrefix(err.Message, "JSON output exceeds") {
			t.Fatalf("limit error message = %q", err.Message)
		}
	}
}

func TestEncodeJSONRejectsUnrepresentableValues(t *testing.T) {
	cases := []any{math.NaN(), math.Inf(1), string([]byte{0xff})}
	for _, value := range cases {
		_, err := EncodeJSON([]any{value}, JSONOptions{})
		if err == nil {
			t.Fatalf("EncodeJSON(%#v) succeeded, want an error", value)
		}
		if err.Code != config.ExitOutput {
			t.Fatalf("EncodeJSON(%#v) status = %d, want %d", value, err.Code, config.ExitOutput)
		}
		if !strings.Contains(err.Message, "cannot encode JSON result") {
			t.Fatalf("EncodeJSON(%#v) message = %q", value, err.Message)
		}
	}
}
