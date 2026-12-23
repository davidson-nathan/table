package query

import (
	"errors"
	"reflect"
	"testing"
)

func mustParseProgram(t *testing.T, source string) *Program {
	t.Helper()
	program, err := ParseProgram([]byte(source), Limits{})
	if err != nil {
		t.Fatalf("ParseProgram(%q) returned error: %v", source, err)
	}
	if program == nil {
		t.Fatalf("ParseProgram(%q) returned a nil program", source)
	}
	return program
}

func mustEval(t *testing.T, source string, input any) []any {
	t.Helper()
	results, err := mustParseProgram(t, source).Eval(input)
	if err != nil {
		t.Fatalf("Eval(%q) returned error: %v", source, err)
	}
	return results
}

func wantEval(t *testing.T, source string, input any, want ...any) {
	t.Helper()
	got := mustEval(t, source, input)
	if len(got) != len(want) {
		t.Fatalf("Eval(%q) returned %d results (%s), want %d", source, len(got), jsonText(t, got), len(want))
	}
	for i := range want {
		if !reflect.DeepEqual(got[i], want[i]) {
			t.Fatalf("Eval(%q) result %d = %#v, want %#v", source, i, got[i], want[i])
		}
	}
}

func wantEvalJSON(t *testing.T, source string, input any, want string) {
	t.Helper()
	got := mustEval(t, source, input)
	if text := jsonText(t, got); text != want {
		t.Fatalf("Eval(%q) = %s, want %s", source, text, want)
	}
}

func jsonText(t *testing.T, value any) string {
	t.Helper()
	data, err := EncodeJSON(value, JSONOptions{})
	if err != nil {
		t.Fatalf("EncodeJSON(%#v) returned error: %v", value, err)
	}
	return string(data)
}

func evalFailure(t *testing.T, source string, input any) *Error {
	t.Helper()
	results, err := mustParseProgram(t, source).Eval(input)
	if err == nil {
		t.Fatalf("Eval(%q) unexpectedly succeeded with %s", source, jsonText(t, results))
	}
	var queryErr *Error
	if !errors.As(err, &queryErr) {
		t.Fatalf("Eval(%q) error type = %T, want *Error", source, err)
	}
	return queryErr
}

func parseFailure(t *testing.T, source string) *Error {
	t.Helper()
	program, err := ParseProgram([]byte(source), Limits{})
	if err == nil {
		t.Fatalf("ParseProgram(%q) unexpectedly succeeded with %#v", source, program)
	}
	var queryErr *Error
	if !errors.As(err, &queryErr) {
		t.Fatalf("ParseProgram(%q) error type = %T, want *Error", source, err)
	}
	return queryErr
}

func wantCategory(t *testing.T, err *Error, want string) {
	t.Helper()
	if err.Category() != want {
		t.Fatalf("error category = %q (%v), want %q", err.Category(), err, want)
	}
}

func wantPosition(t *testing.T, err *Error, offset, line, column int64) {
	t.Helper()
	wantCategory(t, err, CategoryQuery)
	if !err.HasPosition() {
		t.Fatalf("error %v has no source position", err)
	}
	if err.Offset() != offset || err.Line() != line || err.Column() != column {
		t.Fatalf("error position = byte %d (line %d, column %d), want byte %d (line %d, column %d)",
			err.Offset(), err.Line(), err.Column(), offset, line, column)
	}
}

func wantPositionAt(t *testing.T, err *Error, category string, offset, line, column int64) {
	t.Helper()
	wantCategory(t, err, category)
	if !err.HasPosition() {
		t.Fatalf("error %v has no source position", err)
	}
	if err.Offset() != offset || err.Line() != line || err.Column() != column {
		t.Fatalf("error position = byte %d (line %d, column %d), want byte %d (line %d, column %d)",
			err.Offset(), err.Line(), err.Column(), offset, line, column)
	}
}

func wantHasPosition(t *testing.T, err *Error) {
	t.Helper()
	if !err.HasPosition() {
		t.Fatalf("error %v has no source position", err)
	}
	if err.Offset() < 0 || err.Line() < 1 || err.Column() < 1 {
		t.Fatalf("position accessors = (%d, %d, %d), want a valid span", err.Offset(), err.Line(), err.Column())
	}
}

func wantNoPosition(t *testing.T, err *Error) {
	t.Helper()
	if err.HasPosition() {
		t.Fatalf("error %v unexpectedly has a source position", err)
	}
	if err.Offset() != -1 || err.Line() != 0 || err.Column() != 0 {
		t.Fatalf("positionless error accessors = (%d, %d, %d), want (-1, 0, 0)", err.Offset(), err.Line(), err.Column())
	}
}

func object(pairs ...any) *Object {
	o := NewObject()
	for i := 0; i+1 < len(pairs); i += 2 {
		o.Set(pairs[i].(string), pairs[i+1])
	}
	return o
}
