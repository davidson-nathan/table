package query

import "testing"

func TestEvalSelect(t *testing.T) {
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"filters stream", ".[] | select(. > 1)", []any{1.0, 2.0, 3.0}, "[2,3]"},
		{"true", "select(true)", "x", `["x"]`},
		{"false", "select(false)", "x", "[]"},
		{"null", "select(null)", "x", "[]"},
		{"zero is truthy", "select(0)", "x", `["x"]`},
		{"empty string is truthy", `select("")`, "x", `["x"]`},
		{"empty condition", "select(empty)", "x", "[]"},
		{"repeated conditions", "select((true, true))", "x", `["x","x"]`},
		{"mixed conditions", "select((true, false))", "x", `["x"]`},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}
}

func TestEvalMap(t *testing.T) {
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"maps each element", "[1,2] | map(. + 1)", nil, "[[2,3]]"},
		{"flattens results", "[[1,2],[3]] | map(.[])", nil, "[[1,2,3]]"},
		{"empty array", "[] | map(.)", nil, "[[]]"},
		{"no results", "[1,2] | map(empty)", nil, "[[]]"},
		{"multiple results per element", "[1,2] | map((., .))", nil, "[[1,1,2,2]]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}

	t.Run("requires an array", func(t *testing.T) {
		for _, input := range []any{1.0, "x", object(), nil} {
			err := evalFailure(t, "map(.)", input)
			wantCategory(t, err, CategoryEvaluation)
		}
	})
}

func TestEvalSortBy(t *testing.T) {
	cases := []struct {
		name   string
		source string
		want   string
	}{
		{"by key", "[{a: 2}, {a: 1}] | sort_by(.a)", `[[{"a":1},{"a":2}]]`},
		{"stable for equal keys", `[{a: 1, v: "b"}, {a: 1, v: "a"}] | sort_by(.a) | .[] | .v`, `["b","a"]`},
		{"multiple key parts", "[{a: 1, b: 9}, {a: 1}] | sort_by((.a, .b))", `[[{"a":1},{"a":1,"b":9}]]`},
		{"empty array", "[] | sort_by(.a)", "[[]]"},
		{"mixed key kinds", `[{k: "a"}, {k: 1}, {k: null}] | sort_by(.k)`, `[[{"k":null},{"k":1},{"k":"a"}]]`},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, nil, c.want)
		})
	}

	t.Run("requires an array", func(t *testing.T) {
		for _, input := range []any{1.0, "x", object()} {
			err := evalFailure(t, "sort_by(.)", input)
			wantCategory(t, err, CategoryEvaluation)
		}
	})
}

func TestEvalHas(t *testing.T) {
	cases := []struct {
		name   string
		source string
		want   string
	}{
		{"object present", `{a: 1} | has("a")`, "[true]"},
		{"object absent", `{a: 1} | has("b")`, "[false]"},
		{"object multiple keys", `{a: 1} | has(("a", "b"))`, "[true,false]"},
		{"array first index", "[1,2] | has(0)", "[true]"},
		{"array out of range", "[1,2] | has(2)", "[false]"},
		{"array integer valued", "[1,2] | has(1.0)", "[true]"},
		{"array multiple indexes", "[1,2] | has((0, 5))", "[true,false]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, nil, c.want)
		})
	}

	t.Run("rejects invalid arguments", func(t *testing.T) {
		cases := []struct {
			name   string
			source string
			input  any
		}{
			{"fractional array index", "has(1.5)", []any{1.0}},
			{"negative array index", "has(-1)", []any{1.0}},
			{"string on array", `has("a")`, []any{1.0}},
			{"number on object", "has(0)", object("a", 1.0)},
			{"object on scalar", `has("a")`, 1.0},
			{"array on null", "has(0)", nil},
		}
		for _, c := range cases {
			t.Run(c.name, func(t *testing.T) {
				err := evalFailure(t, c.source, c.input)
				wantCategory(t, err, CategoryEvaluation)
			})
		}
	})
}

func TestEvalKeys(t *testing.T) {
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"constructed object", "{b: 1, a: 2} | keys", nil, `[["a","b"]]`},
		{"stored object order", "keys", object("z", 1.0, "a", 2.0), `[["z","a"]]`},
		{"array indexes", "[10,20] | keys", nil, "[[0,1]]"},
		{"empty array", "[] | keys", nil, "[[]]"},
		{"empty object", "{} | keys", nil, "[[]]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}

	t.Run("rejects scalars", func(t *testing.T) {
		for _, input := range []any{"ab", 1.0, true, nil} {
			err := evalFailure(t, "keys", input)
			wantCategory(t, err, CategoryEvaluation)
		}
	})
}

func TestEvalLength(t *testing.T) {
	cases := []struct {
		name  string
		input any
		want  string
	}{
		{"string counts runes", "héllo", "[5]"},
		{"empty string", "", "[0]"},
		{"array", []any{1.0, 2.0}, "[2]"},
		{"object", object("a", 1.0), "[1]"},
		{"null", nil, "[0]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, "length", c.input, c.want)
		})
	}

	t.Run("rejects scalars", func(t *testing.T) {
		for _, input := range []any{true, 1.0} {
			err := evalFailure(t, "length", input)
			wantCategory(t, err, CategoryEvaluation)
		}
	})
}

func TestEvalType(t *testing.T) {
	cases := []struct {
		name  string
		input any
		want  string
	}{
		{"null", nil, `["null"]`},
		{"boolean", true, `["boolean"]`},
		{"number", 1.0, `["number"]`},
		{"string", "s", `["string"]`},
		{"array", []any{}, `["array"]`},
		{"object", object(), `["object"]`},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, "type", c.input, c.want)
		})
	}
}

func TestEvalSortAndUnique(t *testing.T) {
	cases := []struct {
		name   string
		source string
		want   string
	}{
		{"sort numbers", "[3,1,2] | sort", "[[1,2,3]]"},
		{"sort strings", `["b","a"] | sort`, `[["a","b"]]`},
		{"sort across kinds", `[{} ,[], "a", 1, true, null] | sort`, `[[null,true,1,"a",[],{}]]`},
		{"sort empty", "[] | sort", "[[]]"},
		{"unique numbers", "[3,1,2] | unique", "[[1,2,3]]"},
		{"unique duplicates", "[2,1,2] | unique", "[[1,2]]"},
		{"unique strings", `["a","a","b"] | unique`, `[["a","b"]]`},
		{"unique objects", "[{a:1},{a:1},{a:2}] | unique", `[[{"a":1},{"a":2}]]`},
		{"unique keeps distinct kinds", `[1,"1"] | unique`, `[[1,"1"]]`},
		{"unique arrays", "[[1],[1],[2]] | unique", "[[[1],[2]]]"},
		{"unique empty", "[] | unique", "[[]]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, nil, c.want)
		})
	}

	t.Run("requires arrays", func(t *testing.T) {
		for _, source := range []string{"sort", "unique"} {
			for _, input := range []any{1.0, "x", object()} {
				err := evalFailure(t, source, input)
				wantCategory(t, err, CategoryEvaluation)
			}
		}
	})
}

func TestEvalAdd(t *testing.T) {
	cases := []struct {
		name   string
		source string
		want   string
	}{
		{"numbers", "[1,2,3] | add", "[6]"},
		{"empty array", "[] | add", "[null]"},
		{"strings", `["a","b"] | add`, `["ab"]`},
		{"arrays", "[[1],[2]] | add", "[[1,2]]"},
		{"objects", "[{a:1},{b:2}] | add", `[{"a":1,"b":2}]`},
		{"single null", "[null] | add", "[null]"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, nil, c.want)
		})
	}

	t.Run("incompatible elements", func(t *testing.T) {
		for _, source := range []string{`[1,"a"] | add`, "[{a:1},1] | add"} {
			err := evalFailure(t, source, nil)
			wantCategory(t, err, CategoryEvaluation)
		}
	})

	t.Run("requires an array", func(t *testing.T) {
		err := evalFailure(t, "add", object("a", 1.0))
		wantCategory(t, err, CategoryEvaluation)
	})
}

func TestEvalReverse(t *testing.T) {
	cases := []struct {
		name   string
		source string
		input  any
		want   string
	}{
		{"array", "[1,2,3] | reverse", nil, "[[3,2,1]]"},
		{"empty array", "[] | reverse", nil, "[[]]"},
		{"string", `"abc" | reverse`, nil, `["cba"]`},
		{"unicode string", `"héllo" | reverse`, nil, `["olléh"]`},
		{"cell string", "reverse", "abc", `["cba"]`},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantEvalJSON(t, c.source, c.input, c.want)
		})
	}

	t.Run("rejects other kinds", func(t *testing.T) {
		for _, input := range []any{1.0, true, nil, object()} {
			err := evalFailure(t, "reverse", input)
			wantCategory(t, err, CategoryEvaluation)
		}
	})
}
