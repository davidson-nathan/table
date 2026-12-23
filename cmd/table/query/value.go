package query

import (
	"math"
	"sort"
	"unicode/utf8"
)

type Object struct {
	keys             []string
	values           map[string]any
	sortedKeys       []string
	sortedCacheValid bool
	keysSorted       bool
}

func NewObject() *Object { return &Object{values: make(map[string]any)} }

func (o *Object) Set(key string, value any) {
	if o.values == nil {
		o.values = make(map[string]any)
	}
	if _, ok := o.values[key]; !ok {
		o.keys = append(o.keys, key)
		o.keysSorted = false
		o.sortedCacheValid = false
	}
	o.values[key] = value
}

func (o *Object) Get(key string) (any, bool) {
	if o == nil {
		return nil, false
	}
	v, ok := o.values[key]
	return v, ok
}

func (o *Object) Keys() []string {
	if o == nil {
		return nil
	}
	return append([]string(nil), o.keys...)
}

func (o *Object) Len() int {
	if o == nil {
		return 0
	}
	return len(o.keys)
}

func (o *Object) SortKeys() {
	if o == nil {
		return
	}
	sort.Strings(o.keys)
	o.keysSorted = true
	o.sortedKeys = nil
	o.sortedCacheValid = true
}

func (o *Object) orderedKeys() []string {
	if o == nil {
		return nil
	}
	if o.keysSorted {
		return o.keys
	}
	if !o.sortedCacheValid {
		o.sortedKeys = append([]string(nil), o.keys...)
		sort.Strings(o.sortedKeys)
		o.sortedCacheValid = true
	}
	return o.sortedKeys
}

func Kind(v any) string {
	switch v.(type) {
	case nil:
		return "null"
	case bool:
		return "boolean"
	case float64:
		return "number"
	case string:
		return "string"
	case []any:
		return "array"
	case *Object:
		return "object"
	default:
		return "null"
	}
}

func rank(v any) int {
	switch v.(type) {
	case nil:
		return 0
	case bool:
		return 1
	case float64:
		return 2
	case string:
		return 3
	case []any:
		return 4
	case *Object:
		return 5
	default:
		return 0
	}
}

func Compare(a, b any) int {
	ra, rb := rank(a), rank(b)
	if ra < rb {
		return -1
	}
	if ra > rb {
		return 1
	}
	switch x := a.(type) {
	case nil:
		return 0
	case bool:
		y := b.(bool)
		if x == y {
			return 0
		}
		if !x {
			return -1
		}
		return 1
	case float64:
		y := b.(float64)
		if x < y {
			return -1
		}
		if x > y {
			return 1
		}
		return 0
	case string:
		y := b.(string)
		if x < y {
			return -1
		}
		if x > y {
			return 1
		}
		return 0
	case []any:
		y := b.([]any)
		for i := 0; i < len(x) && i < len(y); i++ {
			if c := Compare(x[i], y[i]); c != 0 {
				return c
			}
		}
		return compareInt(len(x), len(y))
	case *Object:
		y := b.(*Object)
		xk, yk := x.orderedKeys(), y.orderedKeys()
		for i := 0; i < len(xk) && i < len(yk); i++ {
			if xk[i] < yk[i] {
				return -1
			}
			if xk[i] > yk[i] {
				return 1
			}
			xv, _ := x.Get(xk[i])
			yv, _ := y.Get(yk[i])
			if c := Compare(xv, yv); c != 0 {
				return c
			}
		}
		return compareInt(len(xk), len(yk))
	default:
		return 0
	}
}

func compareInt(a, b int) int {
	if a < b {
		return -1
	}
	if a > b {
		return 1
	}
	return 0
}

func Equal(a, b any) bool { return Compare(a, b) == 0 }
func Truthy(v any) bool   { return v != nil && v != false }

func validValue(v any) bool {
	switch x := v.(type) {
	case nil, bool:
		return true
	case string:
		return utf8.ValidString(x)
	case float64:
		return !math.IsNaN(x) && !math.IsInf(x, 0)
	case []any:
		for _, e := range x {
			if !validValue(e) {
				return false
			}
		}
		return true
	case *Object:
		if x == nil {
			return true
		}
		for _, k := range x.keys {
			if !utf8.ValidString(k) || !validValue(x.values[k]) {
				return false
			}
		}
		return true
	default:
		return false
	}
}
