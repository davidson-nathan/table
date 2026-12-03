package table

import "unicode/utf8"

type lexicalUnit struct {
	rune  rune
	size  int
	valid bool
}

func decodeLexicalUnit(source []byte, offset int) lexicalUnit {
	if offset < 0 || offset >= len(source) {
		return lexicalUnit{}
	}
	r, size := utf8.DecodeRune(source[offset:])
	return lexicalUnit{rune: r, size: size, valid: r != utf8.RuneError || size != 1}
}

func delimiterForMode(mode Mode) byte {
	if mode == ModeTsv {
		return '\t'
	}
	return ','
}

func isForbiddenDataControl(r rune, mode Mode, quoted bool) bool {
	if r >= 0x20 && r != 0x7f {
		return false
	}
	return !(quoted && mode == ModeTsv && r == '\t')
}
