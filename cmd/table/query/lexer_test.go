package query

import (
	"reflect"
	"testing"
)

func lexAll(t *testing.T, source []byte) ([]token, error) {
	t.Helper()
	l := lexer{src: source}
	tokens := make([]token, 0, 8)
	for {
		tok, err := l.next()
		if err != nil {
			return tokens, err
		}
		tokens = append(tokens, tok)
		if tok.kind == tokEOF {
			return tokens, nil
		}
	}
}

func TestLexerTokenizesText(t *testing.T) {
	cases := []struct {
		name   string
		source string
		want   []string
	}{
		{"identifiers", "foo _bar A1 x9", []string{"foo", "_bar", "A1", "x9"}},
		{"delimiters", "()[]{},.", []string{"(", ")", "[", "]", "{", "}", ",", "."}},
		{"operators", "== != <= >= < > + | ! = :", []string{"==", "!=", "<=", ">=", "<", ">", "+", "|", "!", "=", ":"}},
		{"whitespace", " \t\r\n.a\n", []string{".", "a"}},
		{"string", `"a b"`, []string{`"a b"`}},
		{"number", "1.5e2", []string{"1.5e2"}},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			tokens, err := lexAll(t, []byte(c.source))
			if err != nil {
				t.Fatalf("lexAll(%q) returned error: %v", c.source, err)
			}
			got := make([]string, 0, len(tokens)-1)
			for _, tok := range tokens[:len(tokens)-1] {
				got = append(got, tok.text)
			}
			if !reflect.DeepEqual(got, c.want) {
				t.Fatalf("token texts = %#v, want %#v", got, c.want)
			}
		})
	}
}

func TestLexerTokenPositions(t *testing.T) {
	source := []byte(`.a[0] | "x"`)
	want := []struct {
		kind  tokenKind
		text  string
		start int
		end   int
	}{
		{tokPunct, ".", 0, 1},
		{tokIdent, "a", 1, 2},
		{tokPunct, "[", 2, 3},
		{tokNumber, "0", 3, 4},
		{tokPunct, "]", 4, 5},
		{tokPunct, "|", 6, 7},
		{tokString, `"x"`, 8, 11},
		{tokEOF, "", 11, 11},
	}
	tokens, err := lexAll(t, source)
	if err != nil {
		t.Fatalf("lexAll(%q) returned error: %v", source, err)
	}
	if len(tokens) != len(want) {
		t.Fatalf("token count = %d, want %d", len(tokens), len(want))
	}
	for i, w := range want {
		got := tokens[i]
		if got.kind != w.kind || got.text != w.text || got.start != w.start || got.end != w.end {
			t.Fatalf("token %d = {%d %q %d..%d}, want {%d %q %d..%d}",
				i, got.kind, got.text, got.start, got.end, w.kind, w.text, w.start, w.end)
		}
	}
}

func TestLexerDecodesStrings(t *testing.T) {
	cases := []struct {
		name   string
		source string
		want   string
	}{
		{"empty", `""`, ""},
		{"plain", `"plain"`, "plain"},
		{"quote backslash slash", `"\"\\\/"`, "\"\\/"},
		{"control escapes", `"\b\f\n\r\t"`, "\b\f\n\r\t"},
		{"unicode escapes", `"\u00e9\u20ac"`, "é€"},
		{"surrogate pair", `"\ud83d\ude00"`, "😀"},
		{"raw utf8", `"héllo 😀"`, "héllo 😀"},
		{"nul escape", `"\u0000"`, "\x00"},
		{"mixed", `"a\u00e9b\nc"`, "aéb\nc"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			tokens, err := lexAll(t, []byte(c.source))
			if err != nil {
				t.Fatalf("lexAll(%q) returned error: %v", c.source, err)
			}
			if tokens[0].kind != tokString {
				t.Fatalf("token kind = %d, want string", tokens[0].kind)
			}
			if tokens[0].value != c.want {
				t.Fatalf("decoded string = %q, want %q", tokens[0].value, c.want)
			}
		})
	}
}

func TestLexerDecodesNumbers(t *testing.T) {
	cases := []struct {
		source string
		want   float64
	}{
		{"0", 0},
		{"-1", -1},
		{"1.5", 1.5},
		{"1e3", 1000},
		{"-2.5E-2", -0.025},
		{"0.25", 0.25},
	}
	for _, c := range cases {
		t.Run(c.source, func(t *testing.T) {
			tokens, err := lexAll(t, []byte(c.source))
			if err != nil {
				t.Fatalf("lexAll(%q) returned error: %v", c.source, err)
			}
			if tokens[0].kind != tokNumber {
				t.Fatalf("token kind = %d, want number", tokens[0].kind)
			}
			if tokens[0].value != c.want {
				t.Fatalf("decoded number = %v, want %v", tokens[0].value, c.want)
			}
		})
	}
}

func TestLexerRejectsMalformedTokens(t *testing.T) {
	cases := []struct {
		name   string
		source string
		offset int64
	}{
		{"unterminated string", `"abc`, 0},
		{"unknown escape", `"a\q"`, 0},
		{"short unicode escape", `"\u12"`, 0},
		{"invalid unicode escape", `"\u12g4"`, 0},
		{"lone high surrogate", `"\ud800"`, 0},
		{"lone low surrogate", `"\udc00"`, 0},
		{"high surrogate without low", `"\ud800\u0041"`, 0},
		{"raw newline in string", "\"a\nb\"", 0},
		{"raw control in string", "\"a\x01b\"", 0},
		{"leading zero", "01", 0},
		{"lone minus", "-", 0},
		{"trailing dot", "1.", 0},
		{"empty exponent", "1e", 0},
		{"exponent sign only", "1e+", 0},
		{"overflowing exponent", "1e999", 0},
		{"failure after first token", "foo 01", 4},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			_, err := lexAll(t, []byte(c.source))
			if err == nil {
				t.Fatalf("lexAll(%q) unexpectedly succeeded", c.source)
			}
			queryErr, ok := err.(*Error)
			if !ok {
				t.Fatalf("lexAll(%q) error type = %T, want *Error", c.source, err)
			}
			wantPosition(t, queryErr, c.offset, 1, c.offset+1)
		})
	}
}

func TestLexerHandlesUTF8Source(t *testing.T) {
	cases := []struct {
		name    string
		source  []byte
		wantErr bool
		offset  int64
		value   string
	}{
		{"valid multibyte string", []byte(`"héllo"`), false, 0, "héllo"},
		{"non ascii outside string", []byte("é"), true, 0, ""},
		{"invalid byte after dot", []byte{'.', 0xff}, true, 1, ""},
		{"invalid byte after identifier", []byte{'a', 0xff}, true, 1, ""},
		{"invalid byte inside string", []byte{'"', 0xc3, '"'}, true, 0, ""},
		{"truncated multibyte inside string", []byte{'"', 0xf0, 0x28, 0x8c, 0x28, '"'}, true, 0, ""},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			tokens, err := lexAll(t, c.source)
			if c.wantErr {
				if err == nil {
					t.Fatalf("lexAll(%q) unexpectedly succeeded", c.source)
				}
				queryErr, ok := err.(*Error)
				if !ok {
					t.Fatalf("lexAll(%q) error type = %T, want *Error", c.source, err)
				}
				wantPosition(t, queryErr, c.offset, 1, c.offset+1)
				return
			}
			if err != nil {
				t.Fatalf("lexAll(%q) returned error: %v", c.source, err)
			}
			if tokens[0].value != c.value {
				t.Fatalf("decoded string = %q, want %q", tokens[0].value, c.value)
			}
		})
	}
}
