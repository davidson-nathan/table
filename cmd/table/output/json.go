package output

import (
	"errors"
	"math"
	"sort"
	"strconv"
	"unicode/utf8"

	"table-cli/cmd/table/config"
	"table-cli/cmd/table/query"
)

// JSONOutputLimit bounds the total JSON written by one invocation.
const JSONOutputLimit int64 = 64 << 20

// JSONOptions controls JSON result framing.
type JSONOptions struct {
	Compact  bool
	Raw      bool
	SortKeys bool
}

// errUnmeasurable marks a value whose encoded size cannot be counted. The
// canonical encoder is asked for the authoritative value or error in that case.
var errUnmeasurable = errors.New("unmeasurable json value")

// EncodeJSON encodes every result in order with one terminating newline each.
// Raw output writes string results as their UTF-8 bytes.
//
// Each result is measured exactly before it is encoded, so a result that would
// cross the output limit is rejected without allocating its encoded form.
func EncodeJSON(results []any, opts JSONOptions) ([]byte, *config.Error) {
	indent := "  "
	if opts.Compact {
		indent = ""
	}
	encode := query.JSONOptions{Indent: indent, SortKeys: opts.SortKeys}

	buffer := make([]byte, 0, 1024)
	for _, result := range results {
		if opts.Raw {
			if text, ok := result.(string); ok {
				if int64(len(buffer))+int64(len(text))+1 > JSONOutputLimit {
					return nil, limitError()
				}
				buffer = append(buffer, text...)
				buffer = append(buffer, '\n')
				continue
			}
		}
		if size, err := measureJSON(result, encode, 0); err == nil && int64(len(buffer))+size+1 > JSONOutputLimit {
			return nil, limitError()
		}
		encoded, encodeErr := query.EncodeJSON(result, encode)
		if encodeErr != nil {
			return nil, config.Fail(config.ExitOutput, "cannot encode JSON result: %s", encodeErr)
		}
		if int64(len(buffer))+int64(len(encoded))+1 > JSONOutputLimit {
			return nil, limitError()
		}
		buffer = append(buffer, encoded...)
		buffer = append(buffer, '\n')
	}
	return buffer, nil
}

func limitError() *config.Error {
	return config.Fail(config.ExitOutput, "JSON output exceeds %d bytes", JSONOutputLimit)
}

// measureJSON returns the exact byte length query.EncodeJSON produces for v,
// mirroring its indentation, key ordering, and escaping rules.
func measureJSON(v any, opts query.JSONOptions, depth int) (int64, error) {
	switch x := v.(type) {
	case nil:
		return 4, nil
	case bool:
		if x {
			return 4, nil
		}
		return 5, nil
	case float64:
		if math.IsNaN(x) || math.IsInf(x, 0) {
			return 0, errUnmeasurable
		}
		return int64(len(strconv.FormatFloat(x, 'g', -1, 64))), nil
	case string:
		if !utf8.ValidString(x) {
			return 0, errUnmeasurable
		}
		return measureString(x), nil
	case []any:
		total := int64(2)
		for index, item := range x {
			if index != 0 {
				total++
			}
			if opts.Indent != "" {
				total += int64(1 + (depth+1)*len(opts.Indent))
			}
			size, err := measureJSON(item, opts, depth+1)
			if err != nil {
				return 0, err
			}
			total += size
		}
		if len(x) > 0 && opts.Indent != "" {
			total += int64(1 + depth*len(opts.Indent))
		}
		return total, nil
	case *query.Object:
		if x == nil {
			return 4, nil
		}
		keys := x.Keys()
		if opts.SortKeys {
			sort.Strings(keys)
		}
		total := int64(2)
		for index, key := range keys {
			if !utf8.ValidString(key) {
				return 0, errUnmeasurable
			}
			if index != 0 {
				total++
			}
			if opts.Indent != "" {
				total += int64(1 + (depth+1)*len(opts.Indent))
			}
			total += measureString(key)
			total++
			if opts.Indent != "" {
				total++
			}
			value, _ := x.Get(key)
			size, err := measureJSON(value, opts, depth+1)
			if err != nil {
				return 0, err
			}
			total += size
		}
		if len(keys) > 0 && opts.Indent != "" {
			total += int64(1 + depth*len(opts.Indent))
		}
		return total, nil
	default:
		return 0, errUnmeasurable
	}
}

func measureString(value string) int64 {
	total := int64(2)
	for index := 0; index < len(value); index++ {
		c := value[index]
		switch {
		case c == '"' || c == '\\' || c == '\b' || c == '\f' || c == '\n' || c == '\r' || c == '\t':
			total += 2
		case c < 0x20:
			total += 6
		default:
			total++
		}
	}
	return total
}
