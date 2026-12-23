package query

import (
	"math"
	"sort"
	"unicode/utf8"
)

type evalState struct {
	limits     Limits
	source     []byte
	work       int64
	results    int64
	stringSize int64
	depth      int64
}

func (p *Program) Eval(input any) ([]any, error) {
	if p == nil || p.root == nil {
		return nil, runtimeError(CategoryEvaluation, "program is empty")
	}
	if !validValue(input) {
		return nil, runtimeError(CategoryEvaluation, "input is not a supported value")
	}
	s := &evalState{limits: p.limits, source: p.source}
	return s.eval(p.root, input)
}

func (s *evalState) chargeWork(amount int64) error {
	if amount < 0 || s.work > s.limits.MaxWork-amount {
		return runtimeError(CategoryLimit, "work limit exceeded")
	}
	s.work += amount
	return nil
}

func (s *evalState) emit(values []any, value any) ([]any, error) {
	if err := s.chargeResult(); err != nil {
		return nil, err
	}
	return append(values, value), nil
}

func (s *evalState) chargeResult() error {
	if err := s.chargeWork(1); err != nil {
		return err
	}
	s.results++
	if s.results > s.limits.MaxResults {
		return runtimeError(CategoryLimit, "result limit exceeded")
	}
	return nil
}

func (s *evalState) chargeArrayCopy(lengths ...int) error {
	var work int64
	for _, length := range lengths {
		work += int64(length)
	}
	return s.chargeWork(work)
}

func (s *evalState) addString(n int64) error {
	if n < 0 || s.stringSize > s.limits.MaxStringBytes-n {
		return runtimeError(CategoryLimit, "string byte limit exceeded")
	}
	s.stringSize += n
	return nil
}

func (s *evalState) eval(n *expr, input any) ([]any, error) {
	values, err := s.evalNode(n, input)
	if err != nil {
		return nil, positionError(err, s.source, n.offset)
	}
	return values, nil
}

func (s *evalState) evalNode(n *expr, input any) ([]any, error) {
	if err := s.chargeWork(1); err != nil {
		return nil, err
	}
	s.depth++
	if s.depth > s.limits.MaxDepth {
		s.depth--
		return nil, runtimeError(CategoryLimit, "evaluation depth limit exceeded")
	}
	defer func() { s.depth-- }()
	out := make([]any, 0)
	switch n.kind {
	case exLiteral:
		return s.emit(out, n.value)
	case exPath:
		values := []any{input}
		for _, step := range n.steps {
			if err := s.chargeWork(1); err != nil {
				return nil, err
			}
			next := make([]any, 0)
			for _, value := range values {
				switch step.kind {
				case 'k':
					switch x := value.(type) {
					case *Object:
						v, ok := x.Get(step.key)
						if !ok {
							v = nil
						}
						var err error
						next, err = s.emit(next, v)
						if err != nil {
							return nil, err
						}
					default:
						return nil, runtimeError(CategoryEvaluation, "object key applied to non-object")
					}
				case 'i':
					switch x := value.(type) {
					case []any:
						index := step.index
						if index < 0 {
							index += int64(len(x))
						}
						var v any
						if index >= 0 && index < int64(len(x)) {
							v = x[index]
						}
						var err error
						next, err = s.emit(next, v)
						if err != nil {
							return nil, err
						}
					default:
						return nil, runtimeError(CategoryEvaluation, "array index applied to non-array")
					}
				case 'a':
					switch x := value.(type) {
					case []any:
						for _, v := range x {
							var err error
							next, err = s.emit(next, v)
							if err != nil {
								return nil, err
							}
						}
					case *Object:
						for _, key := range x.Keys() {
							v, _ := x.Get(key)
							var err error
							next, err = s.emit(next, v)
							if err != nil {
								return nil, err
							}
						}
					default:
						return nil, runtimeError(CategoryEvaluation, "iteration applied to non-collection")
					}
				}
			}
			values = next
		}
		for _, v := range values {
			var err error
			out, err = s.emit(out, v)
			if err != nil {
				return nil, err
			}
		}
		return out, nil
	case exComma:
		left, err := s.eval(n.left, input)
		if err != nil {
			return nil, err
		}
		right, err := s.eval(n.right, input)
		if err != nil {
			return nil, err
		}
		return append(left, right...), nil
	case exPipe:
		left, err := s.eval(n.left, input)
		if err != nil {
			return nil, err
		}
		for _, v := range left {
			right, err := s.eval(n.right, v)
			if err != nil {
				return nil, err
			}
			out = append(out, right...)
		}
		return out, nil
	case exCompare, exAdd:
		left, err := s.eval(n.left, input)
		if err != nil {
			return nil, err
		}
		right, err := s.eval(n.right, input)
		if err != nil {
			return nil, err
		}
		for _, a := range left {
			for _, b := range right {
				var value any
				if n.kind == exCompare {
					c := Compare(a, b)
					switch n.op {
					case "==":
						value = c == 0
					case "!=":
						value = c != 0
					case "<":
						value = c < 0
					case "<=":
						value = c <= 0
					case ">":
						value = c > 0
					case ">=":
						value = c >= 0
					}
				} else {
					value, err = s.plus(a, b)
					if err != nil {
						return nil, err
					}
				}
				out, err = s.emit(out, value)
				if err != nil {
					return nil, err
				}
			}
		}
		return out, nil
	case exArray:
		values := make([]any, 0)
		for _, item := range n.items {
			res, err := s.eval(item, input)
			if err != nil {
				return nil, err
			}
			values = append(values, res...)
		}
		return s.emit(out, values)
	case exObject:
		objects := []*Object{NewObject()}
		for _, m := range n.members {
			results, err := s.eval(m.expr, input)
			if err != nil {
				return nil, err
			}
			next := make([]*Object, 0)
			for _, base := range objects {
				for _, value := range results {
					if err := s.chargeResult(); err != nil {
						return nil, err
					}
					copy := cloneObject(base)
					copy.Set(m.key, value)
					next = append(next, copy)
				}
			}
			objects = next
		}
		for _, object := range objects {
			object.SortKeys()
			var err error
			out, err = s.emit(out, object)
			if err != nil {
				return nil, err
			}
		}
		return out, nil
	case exCall:
		return s.call(n, input)
	default:
		return nil, runtimeError(CategoryEvaluation, "invalid expression")
	}
}

func cloneObject(o *Object) *Object {
	out := NewObject()
	for _, key := range o.Keys() {
		value, _ := o.Get(key)
		out.Set(key, value)
	}
	return out
}

func (s *evalState) plus(a, b any) (any, error) {
	switch x := a.(type) {
	case float64:
		y, ok := b.(float64)
		if !ok || math.IsInf(x+y, 0) || math.IsNaN(x+y) {
			return nil, runtimeError(CategoryEvaluation, "incompatible or non-finite addition")
		}
		return x + y, nil
	case string:
		y, ok := b.(string)
		if !ok {
			return nil, runtimeError(CategoryEvaluation, "incompatible addition")
		}
		if err := s.addString(int64(len(x) + len(y))); err != nil {
			return nil, err
		}
		return x + y, nil
	case []any:
		y, ok := b.([]any)
		if !ok {
			return nil, runtimeError(CategoryEvaluation, "incompatible addition")
		}
		if err := s.chargeArrayCopy(len(x), len(y)); err != nil {
			return nil, err
		}
		return append(append([]any(nil), x...), y...), nil
	case *Object:
		y, ok := b.(*Object)
		if !ok {
			return nil, runtimeError(CategoryEvaluation, "incompatible addition")
		}
		result := cloneObject(x)
		for _, key := range y.Keys() {
			value, _ := y.Get(key)
			result.Set(key, value)
		}
		result.SortKeys()
		return result, nil
	default:
		return nil, runtimeError(CategoryEvaluation, "incompatible addition")
	}
}

func (s *evalState) call(n *expr, input any) ([]any, error) {
	out := make([]any, 0)
	switch n.name {
	case "empty":
		return out, nil
	case "select":
		conditions, err := s.eval(n.args[0], input)
		if err != nil {
			return nil, err
		}
		for _, condition := range conditions {
			if Truthy(condition) {
				out, err = s.emit(out, input)
				if err != nil {
					return nil, err
				}
			}
		}
		return out, nil
	case "map":
		array, ok := input.([]any)
		if !ok {
			return nil, runtimeError(CategoryEvaluation, "map requires an array")
		}
		mapped := make([]any, 0)
		for _, item := range array {
			values, err := s.eval(n.args[0], item)
			if err != nil {
				return nil, err
			}
			mapped = append(mapped, values...)
		}
		return s.emit(out, mapped)
	case "sort_by":
		array, ok := input.([]any)
		if !ok {
			return nil, runtimeError(CategoryEvaluation, "sort_by requires an array")
		}
		type keyed struct {
			value any
			keys  []any
		}
		if err := s.chargeArrayCopy(len(array)); err != nil {
			return nil, err
		}
		entries := make([]keyed, 0, len(array))
		for _, item := range array {
			keys, err := s.eval(n.args[0], item)
			if err != nil {
				return nil, err
			}
			entries = append(entries, keyed{value: item, keys: keys})
		}
		sort.SliceStable(entries, func(i, j int) bool {
			a, b := entries[i].keys, entries[j].keys
			for k := 0; k < len(a) && k < len(b); k++ {
				if c := Compare(a[k], b[k]); c != 0 {
					return c < 0
				}
			}
			return len(a) < len(b)
		})
		if err := s.chargeArrayCopy(len(entries)); err != nil {
			return nil, err
		}
		values := make([]any, len(entries))
		for i := range entries {
			values[i] = entries[i].value
		}
		return s.emit(out, values)
	case "has":
		keys, err := s.eval(n.args[0], input)
		if err != nil {
			return nil, err
		}
		for _, key := range keys {
			found := false
			switch x := input.(type) {
			case *Object:
				k, ok := key.(string)
				if !ok {
					return nil, runtimeError(CategoryEvaluation, "object has requires a string key")
				}
				_, found = x.Get(k)
			case []any:
				k, ok := key.(float64)
				if !ok || math.Trunc(k) != k || k < 0 {
					return nil, runtimeError(CategoryEvaluation, "array has requires a non-negative integer index")
				}
				found = k < float64(len(x))
			default:
				return nil, runtimeError(CategoryEvaluation, "has requires an object or array")
			}
			out, err = s.emit(out, found)
			if err != nil {
				return nil, err
			}
		}
		return out, nil
	}
	var value any
	switch n.name {
	case "keys":
		switch x := input.(type) {
		case *Object:
			keys := x.Keys()
			value = make([]any, len(keys))
			for i, key := range keys {
				value.([]any)[i] = key
			}
		case []any:
			value = make([]any, len(x))
			for i := range x {
				value.([]any)[i] = float64(i)
			}
		default:
			return nil, runtimeError(CategoryEvaluation, "keys requires an object or array")
		}
	case "length":
		switch x := input.(type) {
		case nil:
			value = float64(0)
		case string:
			value = float64(utf8.RuneCountInString(x))
		case []any:
			value = float64(len(x))
		case *Object:
			value = float64(x.Len())
		default:
			return nil, runtimeError(CategoryEvaluation, "length requires null, string, array, or object")
		}
	case "type":
		value = Kind(input)
	case "tostring":
		if x, ok := input.(string); ok {
			value = x
		} else {
			data, err := EncodeJSON(input, JSONOptions{})
			if err != nil {
				return nil, runtimeError(CategoryConversion, "value cannot be converted to text")
			}
			if err := s.addString(int64(len(data))); err != nil {
				return nil, err
			}
			value = string(data)
		}
	case "tonumber":
		switch x := input.(type) {
		case float64:
			value = x
		case string:
			end := scanNumber([]byte(x), 0)
			if end != len(x) {
				return nil, runtimeError(CategoryConversion, "string is not a finite number")
			}
			number, ok := parseFiniteNumber(x)
			if !ok {
				return nil, runtimeError(CategoryConversion, "string is not a finite number")
			}
			value = number
		default:
			return nil, runtimeError(CategoryConversion, "value cannot be converted to a number")
		}
	case "sort", "unique":
		array, ok := input.([]any)
		if !ok {
			return nil, runtimeError(CategoryEvaluation, n.name+" requires an array")
		}
		if err := s.chargeArrayCopy(len(array)); err != nil {
			return nil, err
		}
		values := append([]any(nil), array...)
		sort.SliceStable(values, func(i, j int) bool { return Compare(values[i], values[j]) < 0 })
		if n.name == "unique" {
			unique := values[:0]
			for _, item := range values {
				if len(unique) == 0 || !Equal(unique[len(unique)-1], item) {
					unique = append(unique, item)
				}
			}
			values = unique
		}
		value = values
	case "add":
		array, ok := input.([]any)
		if !ok {
			return nil, runtimeError(CategoryEvaluation, "add requires an array")
		}
		if len(array) == 0 {
			value = nil
		} else {
			value = array[0]
			for _, item := range array[1:] {
				var err error
				value, err = s.plus(value, item)
				if err != nil {
					return nil, err
				}
			}
		}
	case "reverse":
		switch x := input.(type) {
		case []any:
			if err := s.chargeArrayCopy(len(x)); err != nil {
				return nil, err
			}
			values := append([]any(nil), x...)
			for i, j := 0, len(values)-1; i < j; i, j = i+1, j-1 {
				values[i], values[j] = values[j], values[i]
			}
			value = values
		case string:
			if err := s.chargeArrayCopy(utf8.RuneCountInString(x)); err != nil {
				return nil, err
			}
			runes := []rune(x)
			for i, j := 0, len(runes)-1; i < j; i, j = i+1, j-1 {
				runes[i], runes[j] = runes[j], runes[i]
			}
			value = string(runes)
			if err := s.addString(int64(len(value.(string)))); err != nil {
				return nil, err
			}
		default:
			return nil, runtimeError(CategoryEvaluation, "reverse requires an array or string")
		}
	default:
		return nil, runtimeError(CategoryEvaluation, "unknown function")
	}
	return s.emit(out, value)
}
