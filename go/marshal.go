package table

import (
	"math"
	"strings"
	"unicode/utf8"
)

func Marshal(tbl *Table, opts Options) ([]byte, error) {
	limits, err := normalizeLimits(opts.Limits)
	if err != nil {
		return nil, err
	}
	if opts.Mode != ModeCsv && opts.Mode != ModeTsv {
		return nil, enforceDiagnosticBudget(newError(CategoryInvalidMode), limits)
	}
	if !tbl.valid() {
		return nil, enforceDiagnosticBudget(newError(CategoryUnsupportedRepresentation), limits)
	}
	if opts.Mode != tbl.mode {
		return nil, enforceDiagnosticBudget(newError(CategoryInvalidMode), limits)
	}
	output, canonicalErr := tbl.canonicalBytes(limits)
	if structured, ok := canonicalErr.(*Error); ok {
		canonicalErr = enforceDiagnosticBudget(structured, limits)
	}
	return output, canonicalErr
}

func (t *Table) CanonicalBytes(limits Limits) ([]byte, error) {
	normalized, err := normalizeLimits(limits)
	if err != nil {
		return nil, err
	}
	if !t.valid() {
		return nil, enforceDiagnosticBudget(newError(CategoryUnsupportedRepresentation), normalized)
	}
	output, canonicalErr := t.canonicalBytes(normalized)
	if structured, ok := canonicalErr.(*Error); ok {
		canonicalErr = enforceDiagnosticBudget(structured, normalized)
	}
	return output, canonicalErr
}

func (t *Table) canonicalBytes(limits Limits) ([]byte, error) {
	if err := validateCanonicalTable(t); err != nil {
		return nil, err
	}
	count, err := measureCanonical(t)
	if err != nil {
		return nil, err
	}
	if count > limits.MaxCanonicalOutputBytes || uint64(count) > uint64(^uint(0)>>1) {
		return nil, resourceError("max_canonical_output_bytes")
	}
	output := make([]byte, 0, int(count))
	if t.header {
		output = appendCanonicalRecord(output, t.columns, t.mode, true)
	}
	for rowIndex, row := range t.rows {
		output = appendCanonicalRecord(output, row, t.mode, !t.header && rowIndex == 0)
	}
	return output, nil
}

func validateCanonicalTable(t *Table) *Error {
	if t.mode != ModeCsv && t.mode != ModeTsv || t.ragged != RaggedError && t.ragged != RaggedPadEmpty && t.ragged != RaggedTruncate {
		return newError(CategoryUnsupportedRepresentation)
	}
	if t.header {
		if len(t.columns) == 0 || t.columnCount != len(t.columns) {
			return newError(CategoryUnsupportedRepresentation)
		}
		seen := make(map[string]struct{}, len(t.columns))
		for _, name := range t.columns {
			if name == "" {
				return newError(CategoryUnsupportedRepresentation)
			}
			if _, exists := seen[name]; exists {
				return newError(CategoryUnsupportedRepresentation)
			}
			seen[name] = struct{}{}
			if err := validateSemanticString(name, t.mode); err != nil {
				return err
			}
		}
	} else if len(t.columns) != 0 {
		return newError(CategoryUnsupportedRepresentation)
	}
	if len(t.rows) > 0 && t.columnCount == 0 {
		return newError(CategoryUnsupportedRepresentation)
	}
	for _, row := range t.rows {
		if len(row) != t.columnCount {
			return newError(CategoryUnsupportedRepresentation)
		}
		for _, cell := range row {
			if err := validateSemanticString(cell, t.mode); err != nil {
				return err
			}
		}
	}
	return nil
}

func validateSemanticString(value string, mode Mode) *Error {
	if !utf8.ValidString(value) {
		return newError(CategoryUnsupportedRepresentation)
	}
	for _, r := range value {
		if r < 0x20 && r != '\n' && !(mode == ModeTsv && r == '\t') || r == 0x7f || r == '\r' {
			return newError(CategoryInvalidControl)
		}
	}
	return nil
}

func measureCanonical(t *Table) (int64, *Error) {
	var count int64
	add := func(amount int64) bool {
		if amount < 0 || amount > math.MaxInt64-count {
			return false
		}
		count += amount
		return true
	}
	measureRecord := func(fields []string, firstRecord bool) bool {
		for fieldIndex, field := range fields {
			if fieldIndex > 0 && !add(1) {
				return false
			}
			quote := canonicalFieldQuoted(field, t.mode, firstRecord && fieldIndex == 0, len(fields))
			length := int64(len(field))
			if quote {
				if !add(2) || length > math.MaxInt64-count {
					return false
				}
				count += length
				for _, r := range field {
					if r == '"' && !add(1) {
						return false
					}
				}
			} else if !add(length) {
				return false
			}
		}
		return add(1)
	}
	if t.header && !measureRecord(t.columns, true) {
		return 0, resourceError("max_canonical_output_bytes")
	}
	for rowIndex, row := range t.rows {
		if !measureRecord(row, !t.header && rowIndex == 0) {
			return 0, resourceError("max_canonical_output_bytes")
		}
	}
	return count, nil
}

func canonicalFieldQuoted(field string, mode Mode, firstField bool, fieldCount int) bool {
	if fieldCount == 1 && field == "" {
		return true
	}
	if firstField && strings.HasPrefix(field, "\ufeff") {
		return true
	}
	for _, r := range field {
		if r == '"' || r == '\n' || mode == ModeCsv && r == ',' || mode == ModeTsv && r == '\t' {
			return true
		}
	}
	return false
}

func appendCanonicalRecord(output []byte, fields []string, mode Mode, firstRecord bool) []byte {
	delimiter := byte(',')
	if mode == ModeTsv {
		delimiter = '\t'
	}
	for fieldIndex, field := range fields {
		if fieldIndex > 0 {
			output = append(output, delimiter)
		}
		if canonicalFieldQuoted(field, mode, firstRecord && fieldIndex == 0, len(fields)) {
			output = append(output, '"')
			for i := 0; i < len(field); i++ {
				if field[i] == '"' {
					output = append(output, '"', '"')
				} else {
					output = append(output, field[i])
				}
			}
			output = append(output, '"')
		} else {
			output = append(output, field...)
		}
	}
	return append(output, '\n')
}
