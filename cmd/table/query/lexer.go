package query

import (
	"math"
	"math/big"
	"strconv"
	"strings"
	"unicode/utf8"
)

type tokenKind uint8

const (
	tokEOF tokenKind = iota
	tokIdent
	tokNumber
	tokString
	tokPunct
)

type token struct {
	kind  tokenKind
	text  string
	value any
	start int
	end   int
}

type lexer struct {
	src []byte
	pos int
}

func (l *lexer) next() (token, error) {
	for l.pos < len(l.src) {
		switch l.src[l.pos] {
		case ' ', '\t', '\r', '\n':
			l.pos++
		default:
			goto scan
		}
	}
scan:
	start := l.pos
	if start == len(l.src) {
		return token{kind: tokEOF, start: start, end: start}, nil
	}
	c := l.src[l.pos]
	if isIdentStart(c) {
		l.pos++
		for l.pos < len(l.src) && isIdentContinue(l.src[l.pos]) {
			l.pos++
		}
		text := string(l.src[start:l.pos])
		return token{kind: tokIdent, text: text, start: start, end: l.pos}, nil
	}
	if c == '"' {
		s, end, err := scanString(l.src, start)
		if err != nil {
			return token{}, queryError(l.src, start, "invalid string literal")
		}
		l.pos = end
		return token{kind: tokString, text: string(l.src[start:end]), value: s, start: start, end: end}, nil
	}
	if c == '-' || c >= '0' && c <= '9' {
		end := scanNumber(l.src, start)
		if end == start {
			return token{}, queryError(l.src, start, "invalid number")
		}
		raw := string(l.src[start:end])
		v, ok := parseFiniteNumber(raw)
		if !ok {
			return token{}, queryError(l.src, start, "invalid finite number")
		}
		l.pos = end
		return token{kind: tokNumber, text: raw, value: v, start: start, end: end}, nil
	}
	for _, op := range []string{"==", "!=", "<=", ">="} {
		if len(l.src)-start >= len(op) && string(l.src[start:start+len(op)]) == op {
			l.pos += len(op)
			return token{kind: tokPunct, text: op, start: start, end: l.pos}, nil
		}
	}
	if c < utf8.RuneSelf {
		l.pos++
		return token{kind: tokPunct, text: string(c), start: start, end: l.pos}, nil
	}
	return token{}, queryError(l.src, start, "unexpected character")
}

func parseFiniteNumber(text string) (float64, bool) {
	if !strings.ContainsAny(text, ".eE") {
		integer, err := strconv.ParseInt(text, 10, 64)
		if err != nil {
			return 0, false
		}
		value, err := strconv.ParseFloat(text, 64)
		if err != nil || math.IsNaN(value) || math.IsInf(value, 0) {
			return 0, false
		}
		exact := new(big.Rat).SetFloat64(value)
		if exact == nil || exact.Cmp(big.NewRat(integer, 1)) != 0 {
			return 0, false
		}
		return value, true
	}
	value, err := strconv.ParseFloat(text, 64)
	return value, err == nil && !math.IsNaN(value) && !math.IsInf(value, 0)
}

func isIdentStart(c byte) bool { return c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c == '_' }
func isIdentContinue(c byte) bool {
	return isIdentStart(c) || c >= '0' && c <= '9'
}

func scanNumber(src []byte, start int) int {
	i := start
	if i < len(src) && src[i] == '-' {
		i++
	}
	if i >= len(src) {
		return start
	}
	if src[i] == '0' {
		i++
		if i < len(src) && src[i] >= '0' && src[i] <= '9' {
			return start
		}
	} else if src[i] >= '1' && src[i] <= '9' {
		for i < len(src) && src[i] >= '0' && src[i] <= '9' {
			i++
		}
	} else {
		return start
	}
	if i < len(src) && src[i] == '.' {
		i++
		begin := i
		for i < len(src) && src[i] >= '0' && src[i] <= '9' {
			i++
		}
		if i == begin {
			return start
		}
	}
	if i < len(src) && (src[i] == 'e' || src[i] == 'E') {
		i++
		if i < len(src) && (src[i] == '+' || src[i] == '-') {
			i++
		}
		begin := i
		for i < len(src) && src[i] >= '0' && src[i] <= '9' {
			i++
		}
		if i == begin {
			return start
		}
	}
	return i
}

func scanString(src []byte, start int) (string, int, error) {
	i := start + 1
	var result strings.Builder
	plain := i
	for i < len(src) {
		c := src[i]
		if c == '"' {
			if !utf8.Valid(src[plain:i]) {
				return "", 0, strconv.ErrSyntax
			}
			result.Write(src[plain:i])
			return result.String(), i + 1, nil
		}
		if c < 0x20 {
			return "", 0, strconv.ErrSyntax
		}
		if c == '\\' {
			if !utf8.Valid(src[plain:i]) {
				return "", 0, strconv.ErrSyntax
			}
			result.Write(src[plain:i])
			i++
			if i >= len(src) {
				return "", 0, strconv.ErrSyntax
			}
			switch src[i] {
			case '"', '\\', '/':
				result.WriteByte(src[i])
			case 'b':
				result.WriteByte('\b')
			case 'f':
				result.WriteByte('\f')
			case 'n':
				result.WriteByte('\n')
			case 'r':
				result.WriteByte('\r')
			case 't':
				result.WriteByte('\t')
			case 'u':
				r, next, ok := unicodeEscape(src, i+1)
				if !ok {
					return "", 0, strconv.ErrSyntax
				}
				if r >= 0xD800 && r <= 0xDBFF {
					if next+2 > len(src) || src[next] != '\\' || src[next+1] != 'u' {
						return "", 0, strconv.ErrSyntax
					}
					low, end, valid := unicodeEscape(src, next+2)
					if !valid || low < 0xDC00 || low > 0xDFFF {
						return "", 0, strconv.ErrSyntax
					}
					r = 0x10000 + (r-0xD800)*0x400 + (low - 0xDC00)
					next = end
				} else if r >= 0xDC00 && r <= 0xDFFF {
					return "", 0, strconv.ErrSyntax
				}
				result.WriteRune(r)
				i = next
				plain = i
				continue
			default:
				return "", 0, strconv.ErrSyntax
			}
			i++
			plain = i
			continue
		}
		i++
	}
	return "", 0, strconv.ErrSyntax
}

func unicodeEscape(src []byte, start int) (rune, int, bool) {
	if start+4 > len(src) {
		return 0, 0, false
	}
	var value rune
	for _, c := range src[start : start+4] {
		value <<= 4
		switch {
		case c >= '0' && c <= '9':
			value += rune(c - '0')
		case c >= 'a' && c <= 'f':
			value += rune(c-'a') + 10
		case c >= 'A' && c <= 'F':
			value += rune(c-'A') + 10
		default:
			return 0, 0, false
		}
	}
	return value, start + 4, true
}
