package query

import (
	"bytes"
	"fmt"
	"strings"
	"testing"
)

func fuzzLimits() Limits {
	return Limits{
		MaxQueryBytes:  4096,
		MaxASTNodes:    256,
		MaxDepth:       32,
		MaxResults:     512,
		MaxWork:        4096,
		MaxStringBytes: 4096,
	}
}

func FuzzParseProgram(f *testing.F) {
	f.Add([]byte(".[] | .name"))
	f.Add([]byte(strings.Repeat("(", 64) + "." + strings.Repeat(")", 64)))
	f.Add([]byte(`"\uD800"`))
	f.Add([]byte(strings.Repeat("a", 1024)))
	f.Add([]byte(`"é雪☃"`))
	f.Fuzz(func(t *testing.T, source []byte) {
		defer recoverFuzzPanic(t)
		_, _ = ParseProgram(source, fuzzLimits())
	})
}

func FuzzEval(f *testing.F) {
	f.Add([]byte(".[]"), []byte{0, 1, 2, 3})
	f.Add([]byte(`"\uD800"`), []byte{4, 5, 6})
	f.Add([]byte(strings.Repeat("(", 64)+"."+strings.Repeat(")", 64)), []byte{7})
	f.Add([]byte(strings.Repeat("a", 1024)), []byte{8})
	f.Add([]byte("é雪☃"), []byte{8, 9})
	f.Fuzz(func(t *testing.T, source, seed []byte) {
		defer recoverFuzzPanic(t)
		program, err := ParseProgram(source, fuzzLimits())
		if err != nil {
			return
		}
		_, _ = program.Eval(fuzzValue(seed, 0))
	})
}

func recoverFuzzPanic(t *testing.T) {
	if recovered := recover(); recovered != nil {
		t.Fatalf("query operation panicked: %v", recovered)
	}
}

func fuzzValue(data []byte, depth int) any {
	if len(data) == 0 {
		return nil
	}
	kind := data[0] % 6
	payload := data[1:]
	switch kind {
	case 0:
		return nil
	case 1:
		return data[0]&1 != 0
	case 2:
		return float64(int8(data[0]))
	case 3:
		if len(payload) > 24 {
			payload = payload[:24]
		}
		return string(bytes.ToValidUTF8(payload, []byte("?")))
	case 4:
		if depth >= 3 {
			return []any{}
		}
		count := len(payload)
		if count > 4 {
			count = 4
		}
		values := make([]any, count)
		for i := 0; i < count; i++ {
			values[i] = fuzzValue([]byte{payload[i]}, depth+1)
		}
		return values
	default:
		object := NewObject()
		count := len(payload)
		if count > 4 {
			count = 4
		}
		for i := 0; i < count; i++ {
			object.Set(fmt.Sprintf("k%d", i), fuzzValue([]byte{payload[i]}, depth+1))
		}
		return object
	}
}
