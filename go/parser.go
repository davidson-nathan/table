package table

import (
	"io"
	"math"
	"os"
	"unicode/utf8"

	"github.com/davidson-nathan/table/go/internal/cst"
)

func Parse(data []byte, opts Options) (*Table, error) {
	normalized, optionError := normalizeOptions(opts, false)
	if optionError != nil {
		return nil, optionError
	}
	limit := normalized.Limits.MaxInputBytes
	input := data
	exceeded := int64(len(data)) > limit
	if exceeded {
		input = data[:int(limit)]
	}
	tbl, _, err := parseSource(input, exceeded, normalized, false)
	if err != nil {
		return nil, enforceDiagnosticBudget(err, normalized.Limits)
	}
	return tbl, nil
}

func ParseReader(reader io.Reader, opts Options) (*Table, error) {
	normalized, optionError := normalizeOptions(opts, false)
	if optionError != nil {
		return nil, optionError
	}
	tbl, _, _, err := parseReaderSource(reader, normalized, false)
	if err != nil {
		return nil, enforceDiagnosticBudget(err, normalized.Limits)
	}
	return tbl, nil
}

func ParseFile(path string, opts Options) (*Table, error) {
	normalized, optionError := normalizeOptions(opts, true)
	if optionError != nil {
		return nil, optionError
	}
	mode, modeError := resolveFileMode(path, normalized.Mode)
	if modeError != nil {
		return nil, enforceDiagnosticBudget(modeError, normalized.Limits)
	}
	normalized.Mode = mode
	file, err := os.Open(path)
	if err != nil {
		return nil, enforceDiagnosticBudget(ioError(), normalized.Limits)
	}
	tbl, _, _, parseErr := parseReaderSource(file, normalized, false)
	closeError := file.Close()
	if parseErr != nil {
		return nil, enforceDiagnosticBudget(parseErr, normalized.Limits)
	}
	if closeError != nil {
		return nil, enforceDiagnosticBudget(ioError(), normalized.Limits)
	}
	return tbl, nil
}

func ParseLossless(data []byte, opts Options) (*SourceTree, error) {
	normalized, optionError := normalizeOptions(opts, false)
	if optionError != nil {
		return nil, optionError
	}
	input := data
	exceeded := int64(len(data)) > normalized.Limits.MaxInputBytes
	if exceeded {
		input = data[:int(normalized.Limits.MaxInputBytes)]
	}
	tbl, tree, err := parseSource(input, exceeded, normalized, true)
	if err != nil {
		return nil, enforceDiagnosticBudget(err, normalized.Limits)
	}
	if int64(len(data)) > normalized.Limits.MaxRetainedSourceBytes {
		return nil, enforceDiagnosticBudget(resourceError("max_retained_source_bytes"), normalized.Limits)
	}
	retained, ok := appendWithinLimit([]byte{}, data, normalized.Limits.MaxRetainedSourceBytes)
	if !ok {
		return nil, enforceDiagnosticBudget(resourceError("max_retained_source_bytes"), normalized.Limits)
	}
	tree.Source = retained
	return &SourceTree{table: tbl, tree: *tree, cellRefs: parsedRefs(tbl, tree, normalized.Header)}, nil
}

func ParseReaderLossless(reader io.Reader, opts Options) (*SourceTree, error) {
	normalized, optionError := normalizeOptions(opts, false)
	if optionError != nil {
		return nil, optionError
	}
	tbl, tree, data, err := parseReaderSource(reader, normalized, true)
	if err != nil {
		return nil, enforceDiagnosticBudget(err, normalized.Limits)
	}
	if int64(len(data)) > normalized.Limits.MaxRetainedSourceBytes {
		return nil, enforceDiagnosticBudget(resourceError("max_retained_source_bytes"), normalized.Limits)
	}
	retained, ok := appendWithinLimit([]byte{}, data, normalized.Limits.MaxRetainedSourceBytes)
	if !ok {
		return nil, enforceDiagnosticBudget(resourceError("max_retained_source_bytes"), normalized.Limits)
	}
	tree.Source = retained
	return &SourceTree{table: tbl, tree: *tree, cellRefs: parsedRefs(tbl, tree, normalized.Header)}, nil
}

func ParseFileLossless(path string, opts Options) (*SourceTree, error) {
	normalized, optionError := normalizeOptions(opts, true)
	if optionError != nil {
		return nil, optionError
	}
	mode, modeError := resolveFileMode(path, normalized.Mode)
	if modeError != nil {
		return nil, enforceDiagnosticBudget(modeError, normalized.Limits)
	}
	normalized.Mode = mode
	file, err := os.Open(path)
	if err != nil {
		return nil, enforceDiagnosticBudget(ioError(), normalized.Limits)
	}
	tbl, tree, data, parseErr := parseReaderSource(file, normalized, true)
	closeError := file.Close()
	if parseErr != nil {
		return nil, enforceDiagnosticBudget(parseErr, normalized.Limits)
	}
	if closeError != nil {
		return nil, enforceDiagnosticBudget(ioError(), normalized.Limits)
	}
	if int64(len(data)) > normalized.Limits.MaxRetainedSourceBytes {
		return nil, enforceDiagnosticBudget(resourceError("max_retained_source_bytes"), normalized.Limits)
	}
	retained, ok := appendWithinLimit([]byte{}, data, normalized.Limits.MaxRetainedSourceBytes)
	if !ok {
		return nil, enforceDiagnosticBudget(resourceError("max_retained_source_bytes"), normalized.Limits)
	}
	tree.Source = retained
	return &SourceTree{table: tbl, tree: *tree, cellRefs: parsedRefs(tbl, tree, normalized.Header)}, nil
}

func Unmarshal(data []byte, destination *Table, opts Options) error {
	if destination == nil {
		return newError(CategoryUnsupportedRepresentation)
	}
	temporary, err := Parse(data, opts)
	if err != nil {
		return err
	}
	*destination = *temporary
	return nil
}

type parser struct {
	data           []byte
	reader         io.Reader
	readerMode     bool
	readerEOF      bool
	readerError    error
	emptyReads     int
	cursor         int
	line           int64
	column         int64
	options        Options
	lossless       bool
	inputExceeded  bool
	metadata       int64
	headerBytes    int64
	totalFields    int64
	totalCellBytes int64
	fieldIndex     int
	builder        *tableBuilder
	tree           *cst.Tree
}

func parseSource(data []byte, inputExceeded bool, opts Options, lossless bool) (*Table, *cst.Tree, *Error) {
	p := &parser{
		data:          data,
		line:          1,
		column:        1,
		options:       opts,
		lossless:      lossless,
		inputExceeded: inputExceeded,
		builder:       newTableBuilder(opts),
	}
	if lossless {
		p.tree = &cst.Tree{Records: []cst.Record{}, LineEndings: []cst.LineEnding{}}
	}
	return p.run()
}

func parseReaderSource(reader io.Reader, opts Options, lossless bool) (*Table, *cst.Tree, []byte, *Error) {
	p := &parser{
		reader:     reader,
		readerMode: true,
		line:       1,
		column:     1,
		options:    opts,
		lossless:   lossless,
		builder:    newTableBuilder(opts),
	}
	if lossless {
		p.tree = &cst.Tree{Records: []cst.Record{}, LineEndings: []cst.LineEnding{}}
	}
	tbl, tree, err := p.run()
	return tbl, tree, p.data, err
}

func (p *parser) run() (*Table, *cst.Tree, *Error) {
	if err := p.consumeLeadingBOM(); err != nil {
		return nil, nil, err
	}
	for {
		if err := p.ensureData(p.cursor + 1); err != nil {
			return nil, nil, err
		}
		if p.cursor >= len(p.data) {
			break
		}
		record, err := p.parseRecord()
		if err != nil {
			return nil, nil, err
		}
		if int64(p.builder.sourceRecords) >= p.options.Limits.MaxRecords {
			return nil, nil, resourceError("max_records")
		}
		sourceRecord := p.builder.sourceRecords
		p.builder.sourceRecords++
		if err := p.chargeMetadata(1); err != nil {
			return nil, nil, err
		}
		if err := p.builder.applyRecord(record, sourceRecord); err != nil {
			return nil, nil, err
		}
		if p.lossless {
			p.tree.Records = append(p.tree.Records, record)
		}
	}
	if p.inputExceeded {
		return nil, nil, resourceError("max_input_bytes")
	}
	tbl := p.builder.finish()
	if p.lossless {
		return tbl, p.tree, nil
	}
	return tbl, nil, nil
}

func (p *parser) consumeLeadingBOM() *Error {
	if p.readerMode {
		if err := p.ensureData(1); err != nil {
			return err
		}
		if len(p.data) == 0 || p.data[0] != 0xef {
			return nil
		}
		if err := p.ensureData(2); err != nil {
			return err
		}
		if len(p.data) < 2 || p.data[1] != 0xbb {
			return nil
		}
		if err := p.ensureData(3); err != nil {
			return err
		}
		if len(p.data) < 3 || p.data[2] != 0xbf {
			return nil
		}
	} else if len(p.data) < 3 || p.data[0] != 0xef || p.data[1] != 0xbb || p.data[2] != 0xbf {
		return nil
	}
	if err := p.ensureRetainedBytes(3); err != nil {
		return err
	}
	if err := p.chargeMetadata(1); err != nil {
		return err
	}
	p.treeBOM(true)
	p.cursor = 3
	p.column++
	return nil
}

func (p *parser) treeBOM(present bool) {
	if p.lossless {
		p.tree.HasBOM = present
	}
}

func (p *parser) ensureData(end int) *Error {
	if !p.readerMode {
		return nil
	}
	if p.reader == nil {
		return ioError()
	}
	if end < 0 {
		return resourceError("max_input_bytes")
	}
	var buffer [4]byte
	for len(p.data) < end {
		if p.readerError != nil {
			return ioError()
		}
		if p.readerEOF {
			return nil
		}
		remaining := p.options.Limits.MaxInputBytes - int64(len(p.data))
		if remaining == 0 {
			var extra [1]byte
			n, err := p.reader.Read(extra[:])
			if n > 0 {
				if err != nil && err != io.EOF {
					return ioError()
				}
				return resourceError("max_input_bytes")
			}
			if err == io.EOF {
				p.readerEOF = true
				return nil
			}
			if err != nil {
				return ioError()
			}
			p.emptyReads++
			if p.emptyReads > 100 {
				return ioError()
			}
			continue
		}
		chunk := end - len(p.data)
		if chunk > len(buffer) {
			chunk = len(buffer)
		}
		if int64(chunk) > remaining {
			chunk = int(remaining)
		}
		n, err := p.reader.Read(buffer[:chunk])
		if n > 0 {
			var appended bool
			p.data, appended = appendWithinLimit(p.data, buffer[:n], p.options.Limits.MaxInputBytes)
			if !appended {
				return resourceError("max_input_bytes")
			}
			p.emptyReads = 0
		}
		if err == io.EOF {
			p.readerEOF = true
		} else if err != nil {
			p.readerError = err
		}
		if n == 0 && err == nil {
			p.emptyReads++
			if p.emptyReads > 100 {
				return ioError()
			}
		}
		if p.readerError != nil && len(p.data) < end {
			return ioError()
		}
	}
	return nil
}

func (p *parser) ensureRuneData() *Error {
	for {
		if p.cursor >= len(p.data) || utf8.FullRune(p.data[p.cursor:]) {
			return nil
		}
		if !p.readerMode || p.readerEOF {
			return nil
		}
		if err := p.ensureData(len(p.data) + 1); err != nil {
			return err
		}
	}
}

func (p *parser) parseRecord() (cst.Record, *Error) {
	recordStart := p.position()
	fields := make([]cst.Field, 0, 1)
	fieldStart := p.position()
	fieldValue := make([]byte, 0)
	fieldQuoted := false
	quoteStart := int64(0)
	quoteSpan := cst.Span{}
	doubledQuotes := make([]cst.Span, 0)
	state := fieldStartState
	for {
		p.fieldIndex = len(fields)
		if err := p.ensureData(p.cursor + 1); err != nil {
			return cst.Record{}, err
		}
		if p.cursor >= len(p.data) {
			if p.inputExceeded {
				return cst.Record{}, resourceError("max_input_bytes")
			}
			switch state {
			case quotedState:
				return cst.Record{}, p.sourceError(CategoryUnterminatedQuotedField, 0, true, true)
			case fieldStartState:
				if len(fields) == 0 {
					return cst.Record{}, p.inputBoundaryError()
				}
				if err := p.commitField(&fields, fieldStart, fieldValue, fieldQuoted, quoteSpan, doubledQuotes); err != nil {
					return cst.Record{}, err
				}
			case unquotedState, afterQuoteState:
				if err := p.commitField(&fields, fieldStart, fieldValue, fieldQuoted, quoteSpan, doubledQuotes); err != nil {
					return cst.Record{}, err
				}
			}
			return p.makeRecord(recordStart, fields, p.position().Offset), nil
		}

		if err := p.ensureRuneData(); err != nil {
			return cst.Record{}, err
		}
		unit := decodeLexicalUnit(p.data, p.cursor)
		r, size := unit.rune, unit.size
		if !unit.valid {
			if p.inputExceeded && !utf8.FullRune(p.data[p.cursor:]) {
				return cst.Record{}, resourceError("max_input_bytes")
			}
			if err := p.ensureRetainedBytes(int64(p.cursor) + 1); err != nil {
				return cst.Record{}, err
			}
			return cst.Record{}, p.sourceError(CategoryInvalidUTF8, 1, true, true)
		}
		if r == '\r' {
			if err := p.ensureData(p.cursor + 2); err != nil {
				return cst.Record{}, err
			}
			if err := p.ensureRetainedBytes(int64(p.cursor) + 1); err != nil {
				return cst.Record{}, err
			}
			if err := p.ensureHeaderBytes(1); err != nil {
				return cst.Record{}, err
			}
			if p.cursor+1 >= len(p.data) || p.data[p.cursor+1] != '\n' {
				if p.inputExceeded && p.cursor+1 == len(p.data) {
					return cst.Record{}, resourceError("max_input_bytes")
				}
				return cst.Record{}, p.sourceError(CategoryInvalidRecord, 1, true, true)
			}
			if err := p.ensureRetainedBytes(int64(p.cursor) + 2); err != nil {
				return cst.Record{}, err
			}
			if err := p.ensureHeaderBytes(2); err != nil {
				return cst.Record{}, err
			}
			switch state {
			case fieldStartState:
				if len(fields) == 0 {
					return cst.Record{}, p.sourceError(CategoryInvalidRecord, 2, false, false)
				}
				if err := p.commitField(&fields, fieldStart, fieldValue, fieldQuoted, quoteSpan, doubledQuotes); err != nil {
					return cst.Record{}, err
				}
			case unquotedState, afterQuoteState:
				if err := p.commitField(&fields, fieldStart, fieldValue, fieldQuoted, quoteSpan, doubledQuotes); err != nil {
					return cst.Record{}, err
				}
			case quotedState:
				if err := p.appendCellBytes(&fieldValue, []byte{'\n'}); err != nil {
					return cst.Record{}, err
				}
			}
			if err := p.consumeLineEnding(2, cst.CarriageReturnLineFeed); err != nil {
				return cst.Record{}, err
			}
			if state == quotedState {
				continue
			}
			return p.makeRecord(recordStart, fields, int64(p.cursor-2)), nil
		}

		if err := p.ensureRetainedBytes(int64(p.cursor) + int64(size)); err != nil {
			return cst.Record{}, err
		}
		if err := p.ensureHeaderBytes(int64(size)); err != nil {
			return cst.Record{}, err
		}
		if r == '\n' {
			if state == fieldStartState && len(fields) == 0 {
				return cst.Record{}, p.sourceError(CategoryInvalidRecord, 1, false, false)
			}
			if state == fieldStartState || state == unquotedState || state == afterQuoteState {
				if err := p.commitField(&fields, fieldStart, fieldValue, fieldQuoted, quoteSpan, doubledQuotes); err != nil {
					return cst.Record{}, err
				}
			}
			if state == quotedState {
				if err := p.appendCellBytes(&fieldValue, []byte{'\n'}); err != nil {
					return cst.Record{}, err
				}
			}
			if err := p.consumeLineEnding(1, cst.LineFeed); err != nil {
				return cst.Record{}, err
			}
			if state == quotedState {
				continue
			}
			return p.makeRecord(recordStart, fields, int64(p.cursor-1)), nil
		}

		delimiter := delimiterForMode(p.options.Mode)
		if state == fieldStartState && r == rune(delimiter) {
			if err := p.commitField(&fields, fieldStart, fieldValue, fieldQuoted, quoteSpan, doubledQuotes); err != nil {
				return cst.Record{}, err
			}
			if err := p.consumeRune(size); err != nil {
				return cst.Record{}, err
			}
			fieldStart = p.position()
			fieldValue = fieldValue[:0]
			fieldQuoted = false
			quoteSpan = cst.Span{}
			doubledQuotes = doubledQuotes[:0]
			state = fieldStartState
			continue
		}
		if state == unquotedState && r == rune(delimiter) {
			if err := p.commitField(&fields, fieldStart, fieldValue, fieldQuoted, quoteSpan, doubledQuotes); err != nil {
				return cst.Record{}, err
			}
			if err := p.consumeRune(size); err != nil {
				return cst.Record{}, err
			}
			fieldStart = p.position()
			fieldValue = fieldValue[:0]
			fieldQuoted = false
			quoteSpan = cst.Span{}
			doubledQuotes = doubledQuotes[:0]
			state = fieldStartState
			continue
		}
		if state == afterQuoteState && r == rune(delimiter) {
			if err := p.commitField(&fields, fieldStart, fieldValue, fieldQuoted, quoteSpan, doubledQuotes); err != nil {
				return cst.Record{}, err
			}
			if err := p.consumeRune(size); err != nil {
				return cst.Record{}, err
			}
			fieldStart = p.position()
			fieldValue = fieldValue[:0]
			fieldQuoted = false
			quoteSpan = cst.Span{}
			doubledQuotes = doubledQuotes[:0]
			state = fieldStartState
			continue
		}

		if r == '"' {
			switch state {
			case fieldStartState:
				fieldQuoted = true
				quoteStart = int64(p.cursor)
				state = quotedState
				if err := p.consumeRune(size); err != nil {
					return cst.Record{}, err
				}
				continue
			case unquotedState:
				return cst.Record{}, p.sourceError(CategoryInvalidQuote, size, true, true)
			case quotedState:
				state = afterQuoteState
				if err := p.consumeRune(size); err != nil {
					return cst.Record{}, err
				}
				quoteSpan = cst.Span{Offset: quoteStart, Length: p.position().Offset - quoteStart}
				continue
			case afterQuoteState:
				doubled := cst.Span{Offset: int64(p.cursor - 1), Length: 2}
				if err := p.chargeMetadata(1); err != nil {
					return cst.Record{}, err
				}
				if p.lossless {
					doubledQuotes = append(doubledQuotes, doubled)
				}
				if err := p.appendCellBytes(&fieldValue, []byte{'"'}); err != nil {
					return cst.Record{}, err
				}
				state = quotedState
				if err := p.consumeRune(size); err != nil {
					return cst.Record{}, err
				}
				quoteSpan = cst.Span{Offset: quoteStart, Length: p.position().Offset - quoteStart}
				continue
			}
		}

		if state == afterQuoteState {
			return cst.Record{}, p.sourceError(CategoryInvalidQuote, size, true, true)
		}
		if state == fieldStartState || state == unquotedState || state == quotedState {
			if isForbiddenDataControl(r, p.options.Mode, state == quotedState) {
				return cst.Record{}, p.sourceError(CategoryInvalidControl, size, true, true)
			}
			if state == fieldStartState {
				state = unquotedState
			}
			encoded := p.data[p.cursor : p.cursor+size]
			if err := p.appendCellBytes(&fieldValue, encoded); err != nil {
				return cst.Record{}, err
			}
			if err := p.consumeRune(size); err != nil {
				return cst.Record{}, err
			}
			continue
		}
	}
}

func (p *parser) commitField(fields *[]cst.Field, start cst.Position, value []byte, quoted bool, quoteSpan cst.Span, doubled []cst.Span) *Error {
	fieldIndex := len(*fields)
	if int64(fieldIndex) >= p.options.Limits.MaxFieldsPerRecord {
		return resourceError("max_fields_per_record")
	}
	if p.totalFields >= p.options.Limits.MaxTotalFields {
		return resourceError("max_total_fields")
	}
	p.totalFields++
	if quoted {
		if err := p.chargeMetadata(1); err != nil {
			return err
		}
	}
	if err := p.chargeMetadata(1); err != nil {
		return err
	}
	field := cst.Field{
		Span:      cst.Span{Offset: start.Offset, Length: p.position().Offset - start.Offset},
		Value:     string(value),
		Quoted:    quoted,
		QuoteSpan: quoteSpan,
		Start:     start,
	}
	if p.lossless {
		field.DoubledQuoteSpans = append([]cst.Span{}, doubled...)
	}
	*fields = append(*fields, field)
	return nil
}

func (p *parser) makeRecord(start cst.Position, fields []cst.Field, dataEnd int64) cst.Record {
	end := p.position().Offset
	if dataEnd < start.Offset {
		dataEnd = start.Offset
	}
	return cst.Record{Span: cst.Span{Offset: start.Offset, Length: end - start.Offset}, DataLength: dataEnd - start.Offset, Fields: fields}
}

func (p *parser) appendCellBytes(value *[]byte, scalar []byte) *Error {
	cellLength := int64(len(*value))
	added := int64(len(scalar))
	if added > math.MaxInt64-cellLength || cellLength+added > p.options.Limits.MaxCellBytes {
		return resourceError("max_cell_bytes")
	}
	if added > math.MaxInt64-p.totalCellBytes || p.totalCellBytes+added > p.options.Limits.MaxTotalCellBytes {
		return resourceError("max_total_cell_bytes")
	}
	remainingTotal := p.options.Limits.MaxTotalCellBytes - p.totalCellBytes
	maxCapacity := p.options.Limits.MaxCellBytes
	if remainingTotal <= math.MaxInt64-cellLength && cellLength+remainingTotal < maxCapacity {
		maxCapacity = cellLength + remainingTotal
	}
	appended, ok := appendWithinLimit(*value, scalar, maxCapacity)
	if !ok {
		return resourceError("max_cell_bytes")
	}
	*value = appended
	p.totalCellBytes += added
	return nil
}

func appendWithinLimit(destination, source []byte, limit int64) ([]byte, bool) {
	maxInt := int(^uint(0) >> 1)
	if len(source) > maxInt-len(destination) {
		return destination, false
	}
	needed := len(destination) + len(source)
	if int64(needed) > limit {
		return destination, false
	}
	if needed <= cap(destination) {
		return append(destination, source...), true
	}
	capacity := cap(destination)
	if capacity == 0 {
		capacity = needed
	} else if capacity <= int(^uint(0)>>1)/2 {
		capacity *= 2
	} else {
		capacity = needed
	}
	if capacity < needed {
		capacity = needed
	}
	if int64(capacity) > limit {
		if limit > int64(maxInt) {
			capacity = maxInt
		} else {
			capacity = int(limit)
		}
	}
	if capacity < needed {
		capacity = needed
	}
	result := make([]byte, len(destination), capacity)
	copy(result, destination)
	return append(result, source...), true
}

func (p *parser) chargeMetadata(units int64) *Error {
	if !p.lossless {
		return nil
	}
	if units < 0 || units > math.MaxInt64-p.metadata || p.metadata+units > p.options.Limits.MaxSyntaxMetadataUnits {
		return resourceError("max_syntax_metadata_units")
	}
	p.metadata += units
	return nil
}

func (p *parser) ensureHeaderBytes(add int64) *Error {
	if p.options.Header != HeaderPresent || p.builder.sourceRecords != 0 {
		return nil
	}
	if add < 0 || add > math.MaxInt64-p.headerBytes || p.headerBytes+add > p.options.Limits.MaxHeaderBytes {
		return resourceError("max_header_bytes")
	}
	return nil
}

func (p *parser) consumeRune(size int) *Error {
	if err := p.ensureRetainedBytes(int64(p.cursor) + int64(size)); err != nil {
		return err
	}
	if err := p.ensureHeaderBytes(int64(size)); err != nil {
		return err
	}
	if p.options.Header == HeaderPresent && p.builder.sourceRecords == 0 {
		p.headerBytes += int64(size)
	}
	p.cursor += size
	p.column++
	return nil
}

func (p *parser) consumeLineEnding(size int, kind cst.LineEndingKind) *Error {
	if err := p.ensureRetainedBytes(int64(p.cursor) + int64(size)); err != nil {
		return err
	}
	if err := p.ensureHeaderBytes(int64(size)); err != nil {
		return err
	}
	if err := p.chargeMetadata(1); err != nil {
		return err
	}
	start := int64(p.cursor)
	if p.options.Header == HeaderPresent && p.builder.sourceRecords == 0 {
		p.headerBytes += int64(size)
	}
	p.cursor += size
	p.line++
	p.column = 1
	if p.lossless {
		p.tree.LineEndings = append(p.tree.LineEndings, cst.LineEnding{Span: cst.Span{Offset: start, Length: int64(size)}, Kind: kind})
	}
	return nil
}

func (p *parser) ensureRetainedBytes(end int64) *Error {
	if p.lossless && (end < 0 || end > p.options.Limits.MaxRetainedSourceBytes) {
		return resourceError("max_retained_source_bytes")
	}
	return nil
}

func (p *parser) position() cst.Position {
	return cst.Position{Offset: int64(p.cursor), Line: p.line, Column: p.column}
}

func (p *parser) sourceError(category ErrorCategory, length int, includeRecord, includeField bool) *Error {
	position := Position{ByteOffset: int64(p.cursor), ByteLength: int64(length), Line: p.line, Column: p.column}
	record := -1
	field := -1
	if includeRecord {
		record = p.builder.sourceRecords
	}
	if includeField {
		field = p.currentFieldIndex()
	}
	return positionedError(category, position, record, field)
}

func (p *parser) currentFieldIndex() int {
	return p.fieldIndex
}

func (p *parser) inputBoundaryError() *Error {
	if p.inputExceeded {
		return resourceError("max_input_bytes")
	}
	return newError(CategoryInvalidRecord)
}

type parserState uint8

const (
	fieldStartState parserState = iota
	unquotedState
	quotedState
	afterQuoteState
)

func parsedRefs(tbl *Table, tree *cst.Tree, header HeaderMode) [][]fieldRef {
	if tbl == nil || tree == nil {
		return nil
	}
	refs := make([][]fieldRef, len(tbl.rows))
	for row := range tbl.rows {
		sourceRecord := row
		if header == HeaderPresent && tbl.header {
			sourceRecord++
		}
		refs[row] = make([]fieldRef, len(tbl.rows[row]))
		for column := range refs[row] {
			if column < len(tree.Records[sourceRecord].Fields) {
				refs[row][column] = fieldRef{record: sourceRecord, field: column}
			} else {
				refs[row][column] = fieldRef{record: -1, field: -1}
			}
		}
	}
	return refs
}
