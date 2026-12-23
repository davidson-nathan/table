package query

import "testing"

func TestLimitsApply(t *testing.T) {
	cases := []struct {
		name       string
		source     string
		limits     Limits
		input      any
		wantErr    bool
		noPosition bool
	}{
		{"query bytes exact", "1234", Limits{MaxQueryBytes: 4}, nil, false, false},
		{"query bytes over", "12345", Limits{MaxQueryBytes: 4}, nil, true, true},
		{"query bytes multibyte exact", `"éé"`, Limits{MaxQueryBytes: 6}, nil, false, false},
		{"query bytes multibyte over", `"éé"`, Limits{MaxQueryBytes: 5}, nil, true, true},
		{"ast nodes exact", "1", Limits{MaxASTNodes: 1}, nil, false, false},
		{"ast nodes over", "1,2", Limits{MaxASTNodes: 1}, nil, true, false},
		{"ast nodes comma exact", "1,2", Limits{MaxASTNodes: 3}, nil, false, false},
		{"ast nodes array over", "[1]", Limits{MaxASTNodes: 1}, nil, true, false},
		{"ast nodes empty object exact", "{}", Limits{MaxASTNodes: 1}, nil, false, false},
		{"ast nodes object member over", "{a: 1}", Limits{MaxASTNodes: 2}, nil, true, false},
		{"parse depth exact", "(.)", Limits{MaxDepth: 2}, nil, false, false},
		{"parse depth over", "(.)", Limits{MaxDepth: 1}, nil, true, false},
		{"parse depth nested exact", "((.))", Limits{MaxDepth: 3}, nil, false, false},
		{"parse depth nested over", "((.))", Limits{MaxDepth: 2}, nil, true, false},
		{"parse depth array exact", "[.]", Limits{MaxDepth: 2}, nil, false, false},
		{"parse depth array over", "[.]", Limits{MaxDepth: 1}, nil, true, false},
		{"eval depth exact", ". | .", Limits{MaxDepth: 2}, nil, false, false},
		{"eval depth over", ". | .", Limits{MaxDepth: 1}, nil, true, false},
		{"results exact", "1,2", Limits{MaxResults: 2}, nil, false, false},
		{"results over", "1,2", Limits{MaxResults: 1}, nil, true, false},
		{"results iterate over", ".[]", Limits{MaxResults: 1}, []any{1.0, 2.0}, true, false},
		{"work exact", "1", Limits{MaxWork: 2}, nil, false, false},
		{"work over", "1", Limits{MaxWork: 1}, nil, true, false},
		{"work empty exact", "empty", Limits{MaxWork: 1}, nil, false, false},
		{"work cumulative exact", "1 | 2", Limits{MaxWork: 5}, nil, false, false},
		{"work cumulative over", "1 | 2", Limits{MaxWork: 4}, nil, true, false},
		{"string bytes exact", `"ab" + "cd"`, Limits{MaxStringBytes: 4}, nil, false, false},
		{"string bytes over", `"ab" + "cd"`, Limits{MaxStringBytes: 3}, nil, true, false},
		{"string bytes accumulated exact", `("a" + "b") + ("c" + "d")`, Limits{MaxStringBytes: 8}, nil, false, false},
		{"string bytes accumulated over", `("a" + "b") + ("c" + "d")`, Limits{MaxStringBytes: 7}, nil, true, false},
		{"string bytes tostring exact", "[1,2] | tostring", Limits{MaxStringBytes: 5}, nil, false, false},
		{"string bytes tostring over", "[1,2] | tostring", Limits{MaxStringBytes: 4}, nil, true, false},
		{"string bytes reverse exact", `"abc" | reverse`, Limits{MaxStringBytes: 3}, nil, false, false},
		{"string bytes reverse over", `"abc" | reverse`, Limits{MaxStringBytes: 2}, nil, true, false},
		{"string bytes free tostring", `"abcdef" | tostring`, Limits{MaxStringBytes: 1}, nil, false, false},
		{"string bytes pipeline exact", `("a" + "b") | . + "c"`, Limits{MaxStringBytes: 5}, nil, false, false},
		{"string bytes pipeline over", `("a" + "b") | . + "c"`, Limits{MaxStringBytes: 4}, nil, true, false},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			program, err := ParseProgram([]byte(c.source), c.limits)
			if err == nil {
				_, err = program.Eval(c.input)
			}
			if !c.wantErr {
				if err != nil {
					t.Fatalf("query %q with limits %+v returned error: %v", c.source, c.limits, err)
				}
				return
			}
			if err == nil {
				t.Fatalf("query %q with limits %+v unexpectedly succeeded", c.source, c.limits)
			}
			queryErr, ok := err.(*Error)
			if !ok {
				t.Fatalf("query %q error type = %T, want *Error", c.source, err)
			}
			wantCategory(t, queryErr, CategoryLimit)
			if c.noPosition {
				wantNoPosition(t, queryErr)
			} else {
				wantHasPosition(t, queryErr)
			}
		})
	}
}

func TestDefaultLimitsMaxResults(t *testing.T) {
	if got, want := DefaultLimits().MaxResults, int64(4<<20); got != want {
		t.Fatalf("DefaultLimits().MaxResults = %d, want %d", got, want)
	}
}

func TestZeroLimitsUseDefaults(t *testing.T) {
	input := make([]any, 0, 1000)
	for i := 0; i < 1000; i++ {
		input = append(input, float64(i))
	}
	program, err := ParseProgram([]byte(".[]"), Limits{})
	if err != nil {
		t.Fatalf("ParseProgram returned error: %v", err)
	}
	results, err := program.Eval(input)
	if err != nil {
		t.Fatalf("Eval returned error: %v", err)
	}
	if len(results) != len(input) {
		t.Fatalf("Eval returned %d results, want %d", len(results), len(input))
	}
}

func TestNegativeLimitsAreRejected(t *testing.T) {
	cases := []struct {
		name    string
		limits  Limits
		message string
	}{
		{"query bytes", Limits{MaxQueryBytes: -1}, "negative query bytes limit"},
		{"ast nodes", Limits{MaxASTNodes: -1}, "negative AST nodes limit"},
		{"depth", Limits{MaxDepth: -1}, "negative depth limit"},
		{"results", Limits{MaxResults: -1}, "negative results limit"},
		{"work", Limits{MaxWork: -1}, "negative work limit"},
		{"string bytes", Limits{MaxStringBytes: -1}, "negative string bytes limit"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			_, err := ParseProgram([]byte("."), c.limits)
			if err == nil {
				t.Fatalf("ParseProgram with limits %+v unexpectedly succeeded", c.limits)
			}
			queryErr, ok := err.(*Error)
			if !ok {
				t.Fatalf("error type = %T, want *Error", err)
			}
			wantCategory(t, queryErr, CategoryLimit)
			wantNoPosition(t, queryErr)
			if got, want := queryErr.Error(), "limit: "+c.message; got != want {
				t.Fatalf("error = %q, want %q", got, want)
			}
		})
	}
}
