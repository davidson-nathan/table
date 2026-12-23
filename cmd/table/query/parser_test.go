package query

import "testing"

func TestParsePrecedenceAndGrouping(t *testing.T) {
	cases := []struct {
		name   string
		source string
		want   string
	}{
		{"add before comparison", "1 + 2 == 3", "[true]"},
		{"comparison before pipe", "1 | 2 == 2", "[true]"},
		{"pipe before comma", "1, 2 | 3", "[1,3]"},
		{"comma after pipe", "1 | 2, 3", "[2,3]"},
		{"grouping around comma", "(1, 2) | 3", "[3,3]"},
		{"grouping around add", "(1 + 2) == 3", "[true]"},
		{"left associative add", "1 + 2 + 3", "[6]"},
		{"left associative pipe", "1 | 2 | 3", "[3]"},
		{"add before pipe", "1 + 2 | . + 10", "[13]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, nil, c.want)
		})
	}
}

func TestParsePathSteps(t *testing.T) {
	nested := object("a", object("b", []any{1.0, object("c", "x")}))
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"identity", ".", []any{1.0, 2.0}, "[[1,2]]"},
		{"named key", ".name", object("name", "Alice"), `["Alice"]`},
		{"missing key", ".missing", object("name", "Alice"), "[null]"},
		{"chained key index", ".a | .b[0]", nested, "[1]"},
		{"string step", `.a["b"][1] | .c`, nested, `["x"]`},
		{"negative index", ".a | .b[-1] | .c", nested, `["x"]`},
		{"out of range", ".a | .b[9]", nested, "[null]"},
		{"out of range negative", ".a | .b[-9]", nested, "[null]"},
		{"index", ".[0]", []any{"a", "b"}, `["a"]`},
		{"last index", ".[-1]", []any{"a", "b"}, `["b"]`},
		{"iterate array", ".[]", []any{1.0, 2.0}, "[1,2]"},
		{"iterate object stored order", ".[]", object("z", 1.0, "a", 2.0), "[1,2]"},
		{"iterate nested", ".a | .b[]", nested, `[1,{"c":"x"}]`},
		{"key then iterate", ".a[]", object("a", []any{1.0, 2.0}), "[1,2]"},
		{"index chain", ".[0][1]", []any{[]any{1.0, 2.0}}, "[2]"},
		{"empty iterate", ".[]", []any{}, "[]"},
		{"empty object iterate", ".[]", object(), "[]"},
		{"escaped key", `.["a b"]`, object("a b", 1.0), "[1]"},
		{"unicode key", `.["é"]`, object("é", "ok"), `["ok"]`},
		{"whitespace inside index", ".[ 0 ]", []any{"x"}, `["x"]`},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}
}

func TestParseConstructors(t *testing.T) {
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"empty array", "[]", nil, "[[]]"},
		{"array", "[1, 2]", nil, "[[1,2]]"},
		{"array from stream", "[.[]]", []any{1.0, 2.0}, "[[1,2]]"},
		{"array of comma result", "[(1, 2)]", nil, "[[1,2]]"},
		{"nested arrays", "[[1],[2]]", nil, "[[[1],[2]]]"},
		{"array with empty", "[empty]", nil, "[[]]"},
		{"array with pipe", "[1 | (2, 3)]", nil, "[[2,3]]"},
		{"empty object", "{}", nil, "[{}]"},
		{"object member", "{a: 1}", nil, `[{"a":1}]`},
		{"object shorthand", "{a}", object("a", 5.0), `[{"a":5}]`},
		{"object string key", `{"k": 1}`, nil, `[{"k":1}]`},
		{"object sorted keys", "{b: 1, a: 2}", nil, `[{"a":2,"b":1}]`},
		{"object generator", "{a: (1, 2)}", nil, `[{"a":1},{"a":2}]`},
		{"object cartesian", "{a: (1, 2), b: (3, 4)}", nil, `[{"a":1,"b":3},{"a":1,"b":4},{"a":2,"b":3},{"a":2,"b":4}]`},
		{"object with empty", "{a: empty}", nil, "[]"},
		{"nested object", "{a: {b: 1}}", nil, `[{"a":{"b":1}}]`},
		{"object from input stream", "{a: .[]}", []any{1.0, 2.0}, `[{"a":1},{"a":2}]`},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}
}

func TestParseCalls(t *testing.T) {
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"zero arity bare", "length", "abc", "[3]"},
		{"single argument", "select(. > 1)", 2.0, "[2]"},
		{"argument generator grouped", "select((true, true))", "in", `["in","in"]`},
		{"nested call", "map(length)", []any{"a", "bb"}, "[[1,2]]"},
		{"call in pipe", `.[] | select(type == "string")`, []any{1.0, "a", true, "b"}, `["a","b"]`},
		{"builtin pipe", "keys | length", object("a", 1.0, "b", 2.0), "[2]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}
}

func TestParseAcceptsWhitespaceAroundTokens(t *testing.T) {
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"around pipe", "  .a \n | \t .b  ", object("a", object("b", 1.0)), "[1]"},
		{"around plus", "1 +\n2", nil, "[3]"},
		{"around comma", "1 ,\n 2", nil, "[1,2]"},
		{"inside index", ".[ 0 ]", []any{"x"}, `["x"]`},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}
}

func TestParseErrorsHaveExactPositions(t *testing.T) {
	cases := []struct {
		name   string
		source string
		offset int64
		line   int64
		column int64
	}{
		{"empty", "", 0, 1, 1},
		{"whitespace only", "   ", 3, 1, 4},
		{"trailing literal", "1 2", 2, 1, 3},
		{"chained comparison", "1 == 1 == 1", 7, 1, 8},
		{"dangling plus", "1 +", 3, 1, 4},
		{"double plus", "1 + + 2", 4, 1, 5},
		{"unclosed group", "(1", 2, 1, 3},
		{"unclosed array", "[1", 2, 1, 3},
		{"unclosed object", "{a: 1", 5, 1, 6},
		{"unclosed shorthand object", "{a", 2, 1, 3},
		{"missing object value", "{a:}", 3, 1, 4},
		{"non identifier object key", "{1: 2}", 1, 1, 2},
		{"trailing array comma", "[1,]", 3, 1, 4},
		{"unknown identifier", "foo", 0, 1, 1},
		{"unknown function", "foo()", 0, 1, 1},
		{"zero arity parenthesized", "length()", 0, 1, 1},
		{"zero arity wrong argument", "length(1)", 0, 1, 1},
		{"duplicate object key", "{a: 1, a: 2}", 7, 1, 8},
		{"duplicate string object key", `{"a": 1, a: 2}`, 9, 1, 10},
		{"missing call argument", "select()", 0, 1, 1},
		{"too many call arguments", "has(1,2)", 0, 1, 1},
		{"unterminated string", `"abc`, 0, 1, 1},
		{"invalid number", "01", 0, 1, 1},
		{"incomplete path step", ".a[", 3, 1, 4},
		{"fractional index", ".a[1.5]", 3, 1, 4},
		{"huge index", ".a[99999999999999999999]", 3, 1, 4},
		{"invalid path step type", ".a[true]", 3, 1, 4},
		{"unclosed index", ".[0", 3, 1, 4},
		{"trailing comparison operator", "1 =", 2, 1, 3},
		{"leading pipe", "|", 0, 1, 1},
		{"leading comma", ",1", 0, 1, 1},
		{"dangling pipe", "1 |", 3, 1, 4},
		{"space separated path", ".a .b", 3, 1, 4},
		{"second dot path", ".a.b", 2, 1, 3},
		{"object member without separator", "{a 1}", 3, 1, 4},
		{"array item without separator", "[1 2]", 3, 1, 4},
		{"adjacent strings", `"a" "b"`, 4, 1, 5},
		{"adjacent booleans", "true false", 5, 1, 6},
		{"double dot", "..", 1, 1, 2},
		{"empty group", "()", 1, 1, 2},
		{"unclosed group after comma", "(1,2", 4, 1, 5},
		{"newline position", "1,\n+", 3, 2, 1},
		{"indented newline position", "1,\n  +", 5, 2, 3},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantPosition(t, parseFailure(t, c.source), c.offset, c.line, c.column)
		})
	}
}
