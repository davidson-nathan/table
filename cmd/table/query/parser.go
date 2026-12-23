package query

import (
	"strconv"
	"strings"
)

type parser struct {
	src    []byte
	limits Limits
	lex    lexer
	cur    token
	nodes  int64
	depth  int64
}

func ParseProgram(source []byte, limits Limits) (*Program, error) {
	normalized, err := normalizeLimits(limits)
	if err != nil {
		return nil, err
	}
	if int64(len(source)) > normalized.MaxQueryBytes {
		return nil, runtimeError(CategoryLimit, "query byte limit exceeded")
	}
	p := &parser{src: append([]byte(nil), source...), limits: normalized, lex: lexer{src: source}}
	if err := p.advance(); err != nil {
		return nil, err
	}
	root, err := p.parseComma()
	if err != nil {
		return nil, err
	}
	if p.cur.kind != tokEOF {
		return nil, queryError(p.src, p.cur.start, "unexpected trailing input")
	}
	return &Program{root: root, limits: normalized, source: append([]byte(nil), source...)}, nil
}

func (p *parser) advance() error {
	t, err := p.lex.next()
	if err != nil {
		return err
	}
	p.cur = t
	return nil
}

func (p *parser) bump(at int) error {
	p.nodes++
	if p.nodes > p.limits.MaxASTNodes {
		return positionError(runtimeError(CategoryLimit, "AST node limit exceeded"), p.src, int64(at))
	}
	return nil
}

func (p *parser) enter() error {
	p.depth++
	if p.depth > p.limits.MaxDepth {
		return positionError(runtimeError(CategoryLimit, "query depth limit exceeded"), p.src, int64(p.cur.start))
	}
	return nil
}
func (p *parser) leave() { p.depth-- }

func (p *parser) expect(s string) error {
	if p.cur.text != s {
		return queryError(p.src, p.cur.start, "expected "+s)
	}
	return p.advance()
}

func (p *parser) parseComma() (*expr, error) {
	left, err := p.parsePipe()
	if err != nil {
		return nil, err
	}
	for p.cur.text == "," {
		operatorAt := p.cur.start
		if err := p.advance(); err != nil {
			return nil, err
		}
		right, err := p.parsePipe()
		if err != nil {
			return nil, err
		}
		if err := p.bump(operatorAt); err != nil {
			return nil, err
		}
		left = &expr{kind: exComma, offset: int64(operatorAt), left: left, right: right}
	}
	return left, nil
}

func (p *parser) parsePipe() (*expr, error) {
	left, err := p.parseCompare()
	if err != nil {
		return nil, err
	}
	for p.cur.text == "|" {
		operatorAt := p.cur.start
		if err := p.advance(); err != nil {
			return nil, err
		}
		right, err := p.parseCompare()
		if err != nil {
			return nil, err
		}
		if err := p.bump(operatorAt); err != nil {
			return nil, err
		}
		left = &expr{kind: exPipe, offset: int64(operatorAt), left: left, right: right}
	}
	return left, nil
}

func (p *parser) parseCompare() (*expr, error) {
	left, err := p.parseAdd()
	if err != nil {
		return nil, err
	}
	switch p.cur.text {
	case "==", "!=", "<", "<=", ">", ">=":
		op := p.cur.text
		operatorAt := p.cur.start
		if err := p.advance(); err != nil {
			return nil, err
		}
		right, err := p.parseAdd()
		if err != nil {
			return nil, err
		}
		if err := p.bump(operatorAt); err != nil {
			return nil, err
		}
		left = &expr{kind: exCompare, offset: int64(operatorAt), op: op, left: left, right: right}
	}
	return left, nil
}

func (p *parser) parseAdd() (*expr, error) {
	left, err := p.parsePrimary()
	if err != nil {
		return nil, err
	}
	for p.cur.text == "+" {
		operatorAt := p.cur.start
		if err := p.advance(); err != nil {
			return nil, err
		}
		right, err := p.parsePrimary()
		if err != nil {
			return nil, err
		}
		if err := p.bump(operatorAt); err != nil {
			return nil, err
		}
		left = &expr{kind: exAdd, offset: int64(operatorAt), left: left, right: right}
	}
	return left, nil
}

func (p *parser) parsePrimary() (*expr, error) {
	if err := p.enter(); err != nil {
		return nil, err
	}
	defer p.leave()
	t := p.cur
	switch t.text {
	case ".":
		if err := p.advance(); err != nil {
			return nil, err
		}
		n := &expr{kind: exPath, offset: int64(t.start)}
		adjacentEnd := t.end
		for p.cur.start == adjacentEnd && (p.cur.kind == tokIdent || p.cur.text == "[") {
			if p.cur.kind == tokIdent {
				cur := p.cur
				if err := p.advance(); err != nil {
					return nil, err
				}
				if err := p.bump(cur.start); err != nil {
					return nil, err
				}
				n.steps = append(n.steps, pathStep{kind: 'k', key: cur.text})
				adjacentEnd = cur.end
				continue
			}
			if err := p.advance(); err != nil {
				return nil, err
			}
			step := pathStep{}
			switch p.cur.kind {
			case tokNumber:
				if strings.ContainsAny(p.cur.text, ".eE") {
					return nil, queryError(p.src, p.cur.start, "array index must be an integer")
				}
				index, parseErr := strconv.ParseInt(p.cur.text, 10, 64)
				if parseErr != nil {
					return nil, queryError(p.src, p.cur.start, "array index is out of range")
				}
				step.kind, step.index = 'i', index
				if err := p.advance(); err != nil {
					return nil, err
				}
			case tokString:
				step.kind, step.key = 'k', p.cur.value.(string)
				if err := p.advance(); err != nil {
					return nil, err
				}
			case tokPunct:
				if p.cur.text != "]" {
					return nil, queryError(p.src, p.cur.start, "invalid path step")
				}
				step.kind = 'a'
			default:
				return nil, queryError(p.src, p.cur.start, "invalid path step")
			}
			stepEnd := p.cur.end
			if err := p.expect("]"); err != nil {
				return nil, err
			}
			if err := p.bump(t.start); err != nil {
				return nil, err
			}
			n.steps = append(n.steps, step)
			adjacentEnd = stepEnd
		}
		if err := p.bump(t.start); err != nil {
			return nil, err
		}
		return n, nil
	case "(", "[", "{":
		return p.parseGroupedOrConstructor()
	case "null", "true", "false":
		var v any
		if t.text == "true" {
			v = true
		} else if t.text == "false" {
			v = false
		}
		if err := p.advance(); err != nil {
			return nil, err
		}
		if err := p.bump(t.start); err != nil {
			return nil, err
		}
		return &expr{kind: exLiteral, offset: int64(t.start), value: v}, nil
	}
	if t.kind == tokString || t.kind == tokNumber {
		if err := p.advance(); err != nil {
			return nil, err
		}
		if err := p.bump(t.start); err != nil {
			return nil, err
		}
		return &expr{kind: exLiteral, offset: int64(t.start), value: t.value}, nil
	}
	if t.kind == tokIdent {
		name := t.text
		if err := p.advance(); err != nil {
			return nil, err
		}
		if p.cur.text == "(" {
			return p.parseCall(name, t.start)
		}
		if !isZeroBuiltin(name) {
			return nil, queryError(p.src, t.start, "unknown identifier")
		}
		if err := p.bump(t.start); err != nil {
			return nil, err
		}
		return &expr{kind: exCall, offset: int64(t.start), name: name}, nil
	}
	return nil, queryError(p.src, t.start, "expected expression")
}

func (p *parser) parseGroupedOrConstructor() (*expr, error) {
	open := p.cur.text
	openAt := p.cur.start
	if err := p.advance(); err != nil {
		return nil, err
	}
	if open == "(" {
		e, err := p.parseComma()
		if err != nil {
			return nil, err
		}
		if err := p.expect(")"); err != nil {
			return nil, err
		}
		return e, nil
	}
	if open == "[" {
		n := &expr{kind: exArray, offset: int64(openAt)}
		if p.cur.text != "]" {
			for {
				item, err := p.parsePipe()
				if err != nil {
					return nil, err
				}
				n.items = append(n.items, item)
				if p.cur.text != "," {
					break
				}
				if err := p.advance(); err != nil {
					return nil, err
				}
			}
		}
		if err := p.expect("]"); err != nil {
			return nil, err
		}
		if err := p.bump(openAt); err != nil {
			return nil, err
		}
		return n, nil
	}
	n := &expr{kind: exObject, offset: int64(openAt)}
	seen := make(map[string]struct{})
	if p.cur.text != "}" {
		for {
			var key string
			var value *expr
			var err error
			keyAt := p.cur.start
			switch p.cur.kind {
			case tokIdent:
				key = p.cur.text
				if err := p.advance(); err != nil {
					return nil, err
				}
				if p.cur.text == ":" {
					if err := p.advance(); err != nil {
						return nil, err
					}
					value, err = p.parsePipe()
					if err != nil {
						return nil, err
					}
				} else {
					value = &expr{kind: exPath, offset: int64(keyAt), steps: []pathStep{{kind: 'k', key: key}}}
					if err := p.bump(keyAt); err != nil {
						return nil, err
					}
					if err := p.bump(keyAt); err != nil {
						return nil, err
					}
				}
			case tokString:
				key = p.cur.value.(string)
				if err := p.advance(); err != nil {
					return nil, err
				}
				if err := p.expect(":"); err != nil {
					return nil, err
				}
				value, err = p.parsePipe()
				if err != nil {
					return nil, err
				}
			default:
				return nil, queryError(p.src, p.cur.start, "expected object key")
			}
			if _, duplicate := seen[key]; duplicate {
				return nil, queryError(p.src, keyAt, "duplicate object key")
			}
			seen[key] = struct{}{}
			if err := p.bump(keyAt); err != nil {
				return nil, err
			}
			n.members = append(n.members, member{key: key, expr: value})
			if p.cur.text != "," {
				break
			}
			if err := p.advance(); err != nil {
				return nil, err
			}
		}
	}
	if err := p.expect("}"); err != nil {
		return nil, err
	}
	if err := p.bump(openAt); err != nil {
		return nil, err
	}
	return n, nil
}

func (p *parser) parseCall(name string, at int) (*expr, error) {
	if isZeroBuiltin(name) {
		return nil, queryError(p.src, at, "zero-arity builtin must be bare")
	}
	if !isCallable(name) {
		return nil, queryError(p.src, at, "unknown function")
	}
	if err := p.advance(); err != nil {
		return nil, err
	}
	n := &expr{kind: exCall, offset: int64(at), name: name}
	if p.cur.text != ")" {
		for {
			arg, err := p.parsePipe()
			if err != nil {
				return nil, err
			}
			n.args = append(n.args, arg)
			if err := p.bump(at); err != nil {
				return nil, err
			}
			if p.cur.text != "," {
				break
			}
			if err := p.advance(); err != nil {
				return nil, err
			}
		}
	}
	if err := p.expect(")"); err != nil {
		return nil, err
	}
	if !validArity(name, len(n.args)) {
		return nil, queryError(p.src, at, "wrong function arity")
	}
	if err := p.bump(at); err != nil {
		return nil, err
	}
	return n, nil
}

func isZeroBuiltin(name string) bool {
	switch name {
	case "keys", "length", "type", "tostring", "tonumber", "sort", "unique", "add", "reverse", "empty":
		return true
	default:
		return false
	}
}
func isCallable(name string) bool {
	return name == "select" || name == "map" || name == "has" || name == "sort_by"
}
func validArity(name string, n int) bool {
	if name == "select" || name == "map" || name == "has" || name == "sort_by" {
		return n == 1
	}
	return false
}
