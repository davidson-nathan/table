package query

import (
	"math"
	"strings"
	"testing"
)

func TestEvalPathErrors(t *testing.T) {
	cases := []struct {
		name   string
		source string
		input  any
		offset int64
	}{
		{"key on number", ".a", 1.0, 0},
		{"key on null", ".a", nil, 0},
		{"key on array", ".a", []any{1.0}, 0},
		{"key on string", ".a", "x", 0},
		{"index on object", ".[0]", object("a", 1.0), 0},
		{"index on string", ".[0]", "x", 0},
		{"index on null", ".[0]", nil, 0},
		{"iterate on string", ".[]", "x", 0},
		{"iterate on number", ".[]", 1.0, 0},
		{"iterate on null", ".[]", nil, 0},
		{"iterate on boolean", ".[]", true, 0},
		{"nested key on number", ".a | .b", object("a", 1.0), 5},
		{"nested index on object", ".a[0]", object("a", object()), 0},
		{"string step on array", `.["k"]`, []any{1.0}, 0},
		{"index after iterate", ".[] | .[0]", []any{1.0}, 6},
		{"key after pipe", "1 | .a", nil, 4},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			err := evalFailure(t, c.source, c.input)
			wantPositionAt(t, err, CategoryEvaluation, c.offset, 1, c.offset+1)
		})
	}
}

func TestEvalGeneratorsAndCombinators(t *testing.T) {
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"identity", ".", nil, "[null]"},
		{"comma", "1, 2", nil, "[1,2]"},
		{"comma order", ".a, .b", object("b", 2.0, "a", 1.0), "[1,2]"},
		{"comma of generators", ".[], .[]", []any{1.0, 2.0}, "[1,2,1,2]"},
		{"pipe", ".[] | .", []any{1.0, 2.0}, "[1,2]"},
		{"pipe fan out", "1 | (2, 3)", nil, "[2,3]"},
		{"pipe over comma", "(1, 2) | (10, 20)", nil, "[10,20,10,20]"},
		{"pipe resets per result", "(1,2) | . + 10", nil, "[11,12]"},
		{"comma inside array", "[(1,2)]", nil, "[[1,2]]"},
		{"pipe inside array", "[1 | (2,3)]", nil, "[[2,3]]"},
		{"generator in object", "{a: .[]}", []any{1.0, 2.0}, `[{"a":1},{"a":2}]`},
		{"cartesian object members", "{a: (1,2), b: (3,4)}", nil, `[{"a":1,"b":3},{"a":1,"b":4},{"a":2,"b":3},{"a":2,"b":4}]`},
		{"empty generator", "empty", nil, "[]"},
		{"empty in comma", "empty, 1", nil, "[1]"},
		{"empty in pipe", "empty | 1", nil, "[]"},
		{"empty in array", "[empty]", nil, "[[]]"},
		{"empty in object", "{a: empty}", nil, "[]"},
		{"select generator", "select((true, false))", "in", `["in"]`},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}
}

func TestEvalPreservesCellStrings(t *testing.T) {
	cells := []any{"30", "true", "1.5"}
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"values stay strings", ".", cells, `[["30","true","1.5"]]`},
		{"cell type", ".[0] | type", cells, `["string"]`},
		{"cell is not a number", ".[0] == 30", cells, "[false]"},
		{"cell plus string", `.[0] + "1"`, cells, `["301"]`},
		{"explicit tonumber", ".[0] | tonumber", cells, "[30]"},
		{"explicit tostring round trip", ".[0] | tonumber | tostring", cells, `["30"]`},
		{"map cell types", "[.[] | type]", cells, `[["string","string","string"]]`},
		{"empty cell is truthy", `.[0] | select(.)`, []any{""}, `[""]`},
		{"zero string is truthy", `.[0] | select(.)`, []any{"0"}, `["0"]`},
		{"null cell is falsy", `.[0] | select(.)`, []any{nil}, "[]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}

	t.Run("cell plus number fails", func(t *testing.T) {
		err := evalFailure(t, `.[0] + 1`, cells)
		wantCategory(t, err, CategoryEvaluation)
	})
}

func TestEvalExplicitConversions(t *testing.T) {
	t.Run("tonumber succeeds", func(t *testing.T) {
		cases := []struct {
			name   string
			source string
			input  any
			want   string
		}{
			{"number", "1 | tonumber", nil, "[1]"},
			{"integer string", `"1" | tonumber`, nil, "[1]"},
			{"exponent string", `"1e3" | tonumber`, nil, "[1000]"},
			{"negative fraction", `"-0.5" | tonumber`, nil, "[-0.5]"},
			{"zero string", `"0" | tonumber`, nil, "[0]"},
			{"cell", ".[0] | tonumber", []any{"30"}, "[30]"},
		}
		for _, c := range cases {
			t.Run(c.name, func(t *testing.T) {
				wantEvalJSON(t, c.source, c.input, c.want)
			})
		}
	})

	t.Run("tonumber rejects", func(t *testing.T) {
		sources := []string{
			`"1."`, `" 1"`, `"1 "`, `"01"`, `"abc"`, `""`, `"1e999"`, `"1x"`,
			`"NaN"`, `"Infinity"`, `true`, `null`, `[]`, `{}`,
		}
		for _, source := range sources {
			t.Run(source, func(t *testing.T) {
				err := evalFailure(t, source+" | tonumber", nil)
				offset := int64(len(source) + 3)
				wantPositionAt(t, err, CategoryConversion, offset, 1, offset+1)
			})
		}
	})

	t.Run("tostring", func(t *testing.T) {
		cases := []struct {
			name   string
			source string
			input  any
			want   string
		}{
			{"string unchanged", `"abc" | tostring`, nil, `["abc"]`},
			{"number", "1 | tostring", nil, `["1"]`},
			{"fraction", "1.5 | tostring", nil, `["1.5"]`},
			{"boolean", "true | tostring", nil, `["true"]`},
			{"null", "null | tostring", nil, `["null"]`},
			{"array", "[1,2] | tostring", nil, `["[1,2]"]`},
			{"constructed object", "{b: 1, a: 2} | tostring", nil, `["{\"a\":2,\"b\":1}"]`},
			{"generator", "(\"x\", 1) | tostring", nil, `["x","1"]`},
			{"cell", ".[0] | tostring", []any{"x"}, `["x"]`},
		}
		for _, c := range cases {
			t.Run(c.name, func(t *testing.T) {
				wantEvalJSON(t, c.source, c.input, c.want)
			})
		}
	})
}

func TestEvalAddition(t *testing.T) {
	cases := []struct {
		name   string
		source string
		want   string
	}{
		{"numbers", "1 + 2", "[3]"},
		{"negative number", "-1 + 2", "[1]"},
		{"fractions", "1.5 + 0.5", "[2]"},
		{"strings", `"a" + "b"`, `["ab"]`},
		{"empty string", `"" + "x"`, `["x"]`},
		{"arrays", "[1] + [2]", "[[1,2]]"},
		{"empty array", "[] + [1]", "[[1]]"},
		{"objects", "{} + {a:1}", `[{"a":1}]`},
		{"object merge", "{a:1} + {b:2}", `[{"a":1,"b":2}]`},
		{"object merge sorts keys", "{b:1} + {a:2}", `[{"a":2,"b":1}]`},
		{"object overwrite", "{a:1} + {a:2}", `[{"a":2}]`},
		{"cartesian order", "(1,2) + (10,20)", "[11,21,12,22]"},
		{"string generator", `"a" + ("b", "c")`, `["ab","ac"]`},
		{"result piped", "[1] + [2] | length", "[2]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, nil, c.want)
		})
	}

	t.Run("incompatible operands", func(t *testing.T) {
		sources := []string{
			`1 + "a"`, `"a" + 1`, `[1] + 1`, `{} + []`, `null + 1`, `true + true`,
			`1e308 + 1e308`, `1 + null`, `"a" + [1]`, `[] + {}`,
		}
		for _, source := range sources {
			t.Run(source, func(t *testing.T) {
				err := evalFailure(t, source, nil)
				offset := int64(strings.Index(source, "+"))
				wantPositionAt(t, err, CategoryEvaluation, offset, 1, offset+1)
			})
		}
	})
}

func TestEvalComparisonOrdering(t *testing.T) {
	cases := []struct {
		name   string
		source string
		want   string
	}{
		{"less", "1 < 2", "[true]"},
		{"less or equal", "2 <= 2", "[true]"},
		{"greater", "2 > 3", "[false]"},
		{"greater or equal", "2 >= 2", "[true]"},
		{"equal", "1 == 1", "[true]"},
		{"not equal", "1 != 1", "[false]"},
		{"equal strings", `"a" == "a"`, "[true]"},
		{"string order", `"a" < "b"`, "[true]"},
		{"string case order", `"Z" < "a"`, "[true]"},
		{"string byte order", `"é" > "z"`, "[true]"},
		{"null before boolean", "null < false", "[true]"},
		{"boolean before number", "false < 0", "[true]"},
		{"number before string", `0 < ""`, "[true]"},
		{"string before array", `"" < []`, "[true]"},
		{"array before object", "[] < {}", "[true]"},
		{"number before numeric string", `1 < "1"`, "[true]"},
		{"array lexicographic", "[1,2] < [1,3]", "[true]"},
		{"array prefix", "[1] < [1,0]", "[true]"},
		{"array element dominates", "[2] > [1,9]", "[true]"},
		{"object by value", "{a:1} < {a:2}", "[true]"},
		{"object by key", "{a:1} < {b:1}", "[true]"},
		{"object ignores stored order", "{b:2,a:1} == {a:1,b:2}", "[true]"},
		{"equal arrays", "[1] == [1]", "[true]"},
		{"equal empty objects", "{} == {}", "[true]"},
		{"unequal arrays", "[1] != [2]", "[true]"},
		{"sort across kinds", `[null,true,1,"a",[],{}] | sort`, `[[null,true,1,"a",[],{}]]`},
		{"cartesian comparison", "(1,2) < 2", "[true,false]"},
		{"comparison against generator", "1 == (1,2)", "[true,false]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, nil, c.want)
		})
	}
}

func TestEvalObjectOrdering(t *testing.T) {
	stored := object("z", 1.0, "a", 2.0, "m", 3.0)
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"stored order preserved", ".", stored, `[{"z":1,"a":2,"m":3}]`},
		{"stored order iterated", ".[]", stored, "[1,2,3]"},
		{"stored order keys", "keys", stored, `[["z","a","m"]]`},
		{"stored order tostring", "tostring", stored, `["{\"z\":1,\"a\":2,\"m\":3}"]`},
		{"constructed keys sorted", "{b: 1, a: 2, c: 3} | keys", nil, `[["a","b","c"]]`},
		{"constructed object sorted", "{b: 1, a: 2}", nil, `[{"a":2,"b":1}]`},
		{"constructed iteration sorted", "{b: 1, a: 2} | .[]", nil, "[2,1]"},
		{"merged keys sorted", "{b: 1} + {a: 2} | keys", nil, `[["a","b"]]`},
		{"nested constructed object", "{z: {b: 1, a: 2}}", nil, `[{"z":{"a":2,"b":1}}]`},
		{"overwrite keeps sorted position", "{a: 1, b: 2} + {a: 3}", nil, `[{"a":3,"b":2}]`},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}
}

func TestEvalEmptyResults(t *testing.T) {
	cases := []struct {
		name   string
		source string
		input  any
	}{
		{"bare empty", "empty", nil},
		{"comma of empties", "empty, empty", nil},
		{"pipe from empty", "empty | length", nil},
		{"filtered stream", "[1,2] | .[] | select(false)", nil},
		{"empty array iteration", "[] | .[]", nil},
		{"empty object iteration", "{} | .[]", nil},
		{"empty before pipe", "select(false) | 1", nil},
		{"empty after value", "1 | empty", nil},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEval(t, c.source, c.input)
		})
	}
}

func TestEvalRejectsUnsupportedInput(t *testing.T) {
	invalidObject := NewObject()
	invalidObject.Set(string([]byte{0xff}), 1.0)
	inputs := []struct {
		name  string
		input any
	}{
		{"nan", math.NaN()},
		{"positive infinity", math.Inf(1)},
		{"negative infinity", math.Inf(-1)},
		{"map", map[string]any{"a": 1}},
		{"struct", struct{}{}},
		{"invalid utf8 string", string([]byte{0xff})},
		{"array with nan", []any{math.NaN()}},
		{"object with infinity", object("a", math.Inf(1))},
		{"object with invalid key", invalidObject},
		{"function", func() {}},
	}
	program := mustParseProgram(t, ".")
	for _, c := range inputs {
		t.Run(c.name, func(t *testing.T) {
			results, err := program.Eval(c.input)
			if err == nil {
				t.Fatalf("Eval(%#v) unexpectedly succeeded with %s", c.input, jsonText(t, results))
			}
			queryErr, ok := err.(*Error)
			if !ok {
				t.Fatalf("Eval(%#v) error type = %T, want *Error", c.input, err)
			}
			wantCategory(t, queryErr, CategoryEvaluation)
			wantNoPosition(t, queryErr)
		})
	}
}

func TestEvalNilProgram(t *testing.T) {
	var program *Program
	results, err := program.Eval(nil)
	if err == nil {
		t.Fatalf("Eval on a nil program unexpectedly succeeded with %s", jsonText(t, results))
	}
	queryErr, ok := err.(*Error)
	if !ok {
		t.Fatalf("Eval on a nil program error type = %T, want *Error", err)
	}
	wantCategory(t, queryErr, CategoryEvaluation)
}

func TestEvalInputIndexKinds(t *testing.T) {
	// Indexes are floats from the query language, while lengths are rune and
	// element counts.
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"integer valued index", ".[1]", []any{"a", "b", "c"}, `["b"]`},
		{"negative index wraps", ".[-2]", []any{"a", "b", "c"}, `["b"]`},
		{"index exactly at length", ".[3]", []any{"a", "b", "c"}, "[null]"},
		{"length counts runes", `"héllo" | length`, nil, "[5]"},
		{"length counts array elements", "[1,2,3] | length", nil, "[3]"},
		{"length counts object entries", "{a:1,b:2} | length", nil, "[2]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}

	t.Run("fractional index is not a path index", func(t *testing.T) {
		err := parseFailure(t, ".[1.5]")
		wantCategory(t, err, CategoryQuery)
	})
}
