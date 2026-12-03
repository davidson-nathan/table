package cst

type Span struct {
	Offset int64
	Length int64
}

type Position struct {
	Offset int64
	Line   int64
	Column int64
}

type Field struct {
	Span              Span
	Value             string
	Quoted            bool
	QuoteSpan         Span
	DoubledQuoteSpans []Span
	Start             Position
}

type Record struct {
	Span       Span
	DataLength int64
	Fields     []Field
}

type LineEnding struct {
	Span Span
	Kind LineEndingKind
}

type Tree struct {
	Source      []byte
	HasBOM      bool
	Records     []Record
	LineEndings []LineEnding
}
