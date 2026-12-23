package query

type exprKind uint8

const (
	exLiteral exprKind = iota
	exPath
	exComma
	exPipe
	exCompare
	exAdd
	exCall
	exArray
	exObject
)

type pathStep struct {
	kind  byte
	key   string
	index int64
}

type member struct {
	key  string
	expr *expr
}

type expr struct {
	kind    exprKind
	offset  int64
	value   any
	op      string
	left    *expr
	right   *expr
	steps   []pathStep
	name    string
	args    []*expr
	items   []*expr
	members []member
}

type Program struct {
	root   *expr
	limits Limits
	source []byte
}
