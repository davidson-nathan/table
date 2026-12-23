package query

import (
	"math"
	"testing"
)

func TestEncodeJSONCompact(t *testing.T) {
	cases := []struct {
		name  string
		value any
		opts  JSONOptions
		want  string
	}{
		{"null", nil, JSONOptions{}, "null"},
		{"true", true, JSONOptions{}, "true"},
		{"false", false, JSONOptions{}, "false"},
		{"integer number", 1.0, JSONOptions{}, "1"},
		{"fraction", 1.5, JSONOptions{}, "1.5"},
		{"large exponent", 1e21, JSONOptions{}, "1e+21"},
		{"small exponent", 1e-7, JSONOptions{}, "1e-07"},
		{"plain decimal", 0.0001, JSONOptions{}, "0.0001"},
		{"string", "abc", JSONOptions{}, `"abc"`},
		{"array", []any{1.0, "a", nil, true}, JSONOptions{}, `[1,"a",null,true]`},
		{"empty array", []any{}, JSONOptions{}, "[]"},
		{"empty object", object(), JSONOptions{}, "{}"},
		{"object stored order", object("b", 1.0, "a", 2.0), JSONOptions{}, `{"b":1,"a":2}`},
		{"object sorted keys", object("b", 1.0, "a", 2.0), JSONOptions{SortKeys: true}, `{"a":2,"b":1}`},
		{"nested", object("a", []any{object("b", nil)}), JSONOptions{}, `{"a":[{"b":null}]}`},
		{"nil object", (*Object)(nil), JSONOptions{}, "null"},
		{"escaped quote and backslash", `a"b\c`, JSONOptions{}, `"a\"b\\c"`},
		{"control escapes", "\b\f\n\r\t", JSONOptions{}, `"\b\f\n\r\t"`},
		{"remaining controls", "\x01\x1f", JSONOptions{}, `"\u0001\u001f"`},
		{"unicode preserved", "é😀", JSONOptions{}, `"é😀"`},
		{"space preserved", " ", JSONOptions{}, `" "`},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			data, err := EncodeJSON(c.value, c.opts)
			if err != nil {
				t.Fatalf("EncodeJSON(%#v) returned error: %v", c.value, err)
			}
			if string(data) != c.want {
				t.Fatalf("EncodeJSON(%#v) = %s, want %s", c.value, data, c.want)
			}
		})
	}
}

func TestEncodeJSONIndented(t *testing.T) {
	cases := []struct {
		name  string
		value any
		opts  JSONOptions
		want  string
	}{
		{"empty array", []any{}, JSONOptions{Indent: "  "}, "[]"},
		{"empty object", object(), JSONOptions{Indent: "  "}, "{}"},
		{"array", []any{1.0, 2.0}, JSONOptions{Indent: "  "}, "[\n  1,\n  2\n]"},
		{
			"object",
			object("a", 1.0, "b", []any{2.0}),
			JSONOptions{Indent: "  "},
			"{\n  \"a\": 1,\n  \"b\": [\n    2\n  ]\n}",
		},
		{
			"sorted object",
			object("b", 1.0, "a", 2.0),
			JSONOptions{Indent: "  ", SortKeys: true},
			"{\n  \"a\": 2,\n  \"b\": 1\n}",
		},
		{
			"tab indent",
			[]any{[]any{1.0}},
			JSONOptions{Indent: "\t"},
			"[\n\t[\n\t\t1\n\t]\n]",
		},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			data, err := EncodeJSON(c.value, c.opts)
			if err != nil {
				t.Fatalf("EncodeJSON(%#v) returned error: %v", c.value, err)
			}
			if string(data) != c.want {
				t.Fatalf("EncodeJSON(%#v) = %q, want %q", c.value, data, c.want)
			}
		})
	}
}

func TestEncodeJSONSortedKeysDoesNotReorderObject(t *testing.T) {
	o := object("b", 1.0, "a", 2.0)
	if _, err := EncodeJSON(o, JSONOptions{SortKeys: true}); err != nil {
		t.Fatalf("EncodeJSON returned error: %v", err)
	}
	if got, want := o.Keys(), []string{"b", "a"}; len(got) != len(want) || got[0] != want[0] || got[1] != want[1] {
		t.Fatalf("object keys after encoding = %#v, want %#v", got, want)
	}
}

func TestEncodeJSONRejectsInvalidValues(t *testing.T) {
	invalidKey := NewObject()
	invalidKey.Set(string([]byte{0xff}), 1.0)
	cases := []struct {
		name  string
		value any
	}{
		{"invalid utf8 string", string([]byte{0xff})},
		{"invalid utf8 key", invalidKey},
		{"nan", math.NaN()},
		{"positive infinity", math.Inf(1)},
		{"negative infinity", math.Inf(-1)},
		{"unsupported type", make(chan int)},
		{"nested nan", []any{math.NaN()}},
		{"nested invalid string", object("a", string([]byte{0xc3}))},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			data, err := EncodeJSON(c.value, JSONOptions{})
			if err == nil {
				t.Fatalf("EncodeJSON(%#v) unexpectedly succeeded with %s", c.value, data)
			}
			queryErr, ok := err.(*Error)
			if !ok {
				t.Fatalf("EncodeJSON(%#v) error type = %T, want *Error", c.value, err)
			}
			wantCategory(t, queryErr, CategoryConversion)
			wantNoPosition(t, queryErr)
		})
	}
}
