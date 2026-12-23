package query

import "testing"

func TestQueryErrorReportsPositionAndMessage(t *testing.T) {
	err := queryError([]byte("ab\ncd\nef"), 7, "boom")

	if got, want := err.Error(), "query: boom at byte 7 (line 3, column 2)"; got != want {
		t.Fatalf("Error() = %q, want %q", got, want)
	}
	if err.Category() != CategoryQuery {
		t.Fatalf("Category() = %q, want %q", err.Category(), CategoryQuery)
	}
	if !err.HasPosition() || err.Offset() != 7 || err.Line() != 3 || err.Column() != 2 {
		t.Fatalf("position = (%t, %d, %d, %d), want (true, 7, 3, 2)",
			err.HasPosition(), err.Offset(), err.Line(), err.Column())
	}
}

func TestQueryErrorClampsOffset(t *testing.T) {
	source := []byte("abc")
	cases := []struct {
		name   string
		offset int
		want   int64
		column int64
	}{
		{"negative", -5, 0, 1},
		{"beyond source", 99, 3, 4},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			err := queryError(source, c.offset, "boom")
			if err.Offset() != c.want || err.Line() != 1 || err.Column() != c.column {
				t.Fatalf("position = (%d, %d, %d), want (%d, 1, %d)",
					err.Offset(), err.Line(), err.Column(), c.want, c.column)
			}
		})
	}
}

func TestQueryErrorOffsetCountsBytes(t *testing.T) {
	err := parseFailure(t, `"é" +`)
	if err.Offset() != 6 {
		t.Fatalf("Offset() = %d, want 6", err.Offset())
	}
	if err.Line() != 1 {
		t.Fatalf("Line() = %d, want 1", err.Line())
	}
}

func TestParseMalformedUTF8Source(t *testing.T) {
	cases := []struct {
		name   string
		source []byte
		offset int64
		line   int64
		column int64
	}{
		{"outside string", []byte{'.', 0xff}, 1, 1, 2},
		{"after newline", []byte("1\n\xff"), 2, 2, 1},
		{"inside string", []byte{'"', 0xff, '"'}, 0, 1, 1},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			_, err := ParseProgram(c.source, Limits{})
			if err == nil {
				t.Fatalf("ParseProgram(%q) unexpectedly succeeded", c.source)
			}
			queryErr, ok := err.(*Error)
			if !ok {
				t.Fatalf("ParseProgram(%q) error type = %T, want *Error", c.source, err)
			}
			wantPosition(t, queryErr, c.offset, c.line, c.column)
		})
	}
}

func TestRuntimeErrorHasNoPosition(t *testing.T) {
	err := runtimeError(CategoryLimit, "over budget")
	if got, want := err.Error(), "limit: over budget"; got != want {
		t.Fatalf("Error() = %q, want %q", got, want)
	}
	if err.Category() != CategoryLimit {
		t.Fatalf("Category() = %q, want %q", err.Category(), CategoryLimit)
	}
	wantNoPosition(t, err)
}

func TestNilErrorIsSafe(t *testing.T) {
	var err *Error
	if got := err.Error(); got != "" {
		t.Fatalf("nil error Error() = %q, want empty", got)
	}
}
