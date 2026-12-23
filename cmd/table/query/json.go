package query

import (
	"bytes"
	"fmt"
	"math"
	"sort"
	"strconv"
	"unicode/utf8"
)

type JSONOptions struct {
	Indent   string
	SortKeys bool
}

func EncodeJSON(v any, opts JSONOptions) ([]byte, error) {
	if !validValue(v) {
		return nil, runtimeError(CategoryConversion, "value is not representable as JSON")
	}
	var b bytes.Buffer
	if err := appendJSON(&b, v, opts, 0); err != nil {
		return nil, err
	}
	return b.Bytes(), nil
}

func appendJSON(b *bytes.Buffer, v any, opts JSONOptions, depth int) error {
	indent := func(level int) {
		b.WriteByte('\n')
		for i := 0; i < level; i++ {
			b.WriteString(opts.Indent)
		}
	}
	switch x := v.(type) {
	case nil:
		b.WriteString("null")
	case bool:
		b.WriteString(strconv.FormatBool(x))
	case float64:
		if math.IsNaN(x) || math.IsInf(x, 0) {
			return runtimeError(CategoryConversion, "non-finite number")
		}
		b.WriteString(strconv.FormatFloat(x, 'g', -1, 64))
	case string:
		if !utf8.ValidString(x) {
			return runtimeError(CategoryConversion, "invalid UTF-8 string")
		}
		appendJSONString(b, x)
	case []any:
		b.WriteByte('[')
		for i, item := range x {
			if i != 0 {
				b.WriteByte(',')
			}
			if opts.Indent != "" {
				indent(depth + 1)
			}
			if err := appendJSON(b, item, opts, depth+1); err != nil {
				return err
			}
		}
		if len(x) > 0 && opts.Indent != "" {
			indent(depth)
		}
		b.WriteByte(']')
	case *Object:
		if x == nil {
			b.WriteString("null")
			break
		}
		keys := x.Keys()
		if opts.SortKeys {
			sort.Strings(keys)
		}
		b.WriteByte('{')
		for i, key := range keys {
			if !utf8.ValidString(key) {
				return runtimeError(CategoryConversion, "invalid UTF-8 object key")
			}
			if i != 0 {
				b.WriteByte(',')
			}
			if opts.Indent != "" {
				indent(depth + 1)
			}
			appendJSONString(b, key)
			b.WriteByte(':')
			if opts.Indent != "" {
				b.WriteByte(' ')
			}
			value, _ := x.Get(key)
			if err := appendJSON(b, value, opts, depth+1); err != nil {
				return err
			}
		}
		if len(keys) > 0 && opts.Indent != "" {
			indent(depth)
		}
		b.WriteByte('}')
	default:
		return fmt.Errorf("unsupported JSON value")
	}
	return nil
}

func appendJSONString(b *bytes.Buffer, s string) {
	const hex = "0123456789abcdef"
	b.WriteByte('"')
	for i := 0; i < len(s); i++ {
		c := s[i]
		switch c {
		case '"', '\\':
			b.WriteByte('\\')
			b.WriteByte(c)
		case '\b':
			b.WriteString(`\b`)
		case '\f':
			b.WriteString(`\f`)
		case '\n':
			b.WriteString(`\n`)
		case '\r':
			b.WriteString(`\r`)
		case '\t':
			b.WriteString(`\t`)
		default:
			if c < 0x20 {
				b.WriteString(`\u00`)
				b.WriteByte(hex[c>>4])
				b.WriteByte(hex[c&15])
			} else {
				b.WriteByte(c)
			}
		}
	}
	b.WriteByte('"')
}
