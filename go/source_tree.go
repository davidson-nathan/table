package table

import "github.com/davidson-nathan/table/go/internal/cst"

type SourceSpan struct {
	ByteOffset int64
	ByteLength int64
}

type SourceTree struct {
	table    *Table
	tree     cst.Tree
	cellRefs [][]fieldRef
}

func (s *SourceTree) Table() *Table {
	if s == nil {
		return nil
	}
	return s.table.clone()
}

func (s *SourceTree) IdentityBytes() []byte {
	if s == nil {
		return nil
	}
	return append([]byte{}, s.tree.Source...)
}

func (s *SourceTree) HasBOM() bool { return s != nil && s.tree.HasBOM }

func (s *SourceTree) SourceLength() int64 {
	if s == nil {
		return 0
	}
	return int64(len(s.tree.Source))
}

func (s *SourceTree) RecordSpan(record int) (SourceSpan, bool) {
	if s == nil || record < 0 || record >= len(s.tree.Records) {
		return SourceSpan{}, false
	}
	span := s.tree.Records[record].Span
	return SourceSpan{ByteOffset: span.Offset, ByteLength: span.Length}, true
}

func (s *SourceTree) FieldSpan(record, field int) (SourceSpan, bool) {
	if s == nil || record < 0 || record >= len(s.tree.Records) || field < 0 || field >= len(s.tree.Records[record].Fields) {
		return SourceSpan{}, false
	}
	span := s.tree.Records[record].Fields[field].Span
	return SourceSpan{ByteOffset: span.Offset, ByteLength: span.Length}, true
}

func (s *SourceTree) CellSpan(row, column int) (SourceSpan, bool) {
	if s == nil || row < 0 || row >= len(s.cellRefs) || column < 0 || column >= len(s.cellRefs[row]) {
		return SourceSpan{}, false
	}
	ref := s.cellRefs[row][column]
	if ref.record < 0 || ref.record >= len(s.tree.Records) || ref.field < 0 || ref.field >= len(s.tree.Records[ref.record].Fields) {
		return SourceSpan{}, false
	}
	span := s.tree.Records[ref.record].Fields[ref.field].Span
	return SourceSpan{ByteOffset: span.Offset, ByteLength: span.Length}, true
}
