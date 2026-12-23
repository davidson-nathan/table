package query

type Limits struct {
	MaxQueryBytes  int64
	MaxASTNodes    int64
	MaxDepth       int64
	MaxResults     int64
	MaxWork        int64
	MaxStringBytes int64
}

func DefaultLimits() Limits {
	return Limits{
		MaxQueryBytes: 1 << 20, MaxASTNodes: 4096, MaxDepth: 128,
		MaxResults: 4 << 20, MaxWork: 10_000_000, MaxStringBytes: 64 << 20,
	}
}

func normalizeLimits(l Limits) (Limits, error) {
	d := DefaultLimits()
	values := []*int64{&l.MaxQueryBytes, &l.MaxASTNodes, &l.MaxDepth, &l.MaxResults, &l.MaxWork, &l.MaxStringBytes}
	defaults := []int64{d.MaxQueryBytes, d.MaxASTNodes, d.MaxDepth, d.MaxResults, d.MaxWork, d.MaxStringBytes}
	names := []string{"query bytes", "AST nodes", "depth", "results", "work", "string bytes"}
	for i, p := range values {
		if *p < 0 {
			return Limits{}, runtimeError(CategoryLimit, "negative "+names[i]+" limit")
		}
		if *p == 0 {
			*p = defaults[i]
		}
	}
	return l, nil
}
