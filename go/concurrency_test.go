package table

import (
	"fmt"
	"sync"
	"testing"
)

func TestConcurrentPublishedReadsAndIndependentParses(t *testing.T) {
	opts := DefaultOptions()
	opts.Header = HeaderPresent
	tree, err := ParseLossless([]byte("name,value\nalpha,one\nbeta,two\n"), opts)
	if err != nil {
		t.Fatal(err)
	}
	tbl := tree.Table()
	var wait sync.WaitGroup
	errorsFound := make(chan error, 16)
	for worker := 0; worker < 16; worker++ {
		wait.Add(1)
		go func(worker int) {
			defer wait.Done()
			for iteration := 0; iteration < 100; iteration++ {
				if value, ok := tbl.Cell(1, 1); !ok || value != "two" {
					errorsFound <- fmt.Errorf("concurrent cell read returned %q, %t", value, ok)
					return
				}
				if _, ok := tbl.ColumnIndex("value"); !ok {
					errorsFound <- fmt.Errorf("concurrent column lookup failed")
					return
				}
				if _, err := tbl.CanonicalBytes(Limits{}); err != nil {
					errorsFound <- err
					return
				}
				if len(tree.IdentityBytes()) == 0 || !tree.Table().EqualFull(tbl) {
					errorsFound <- fmt.Errorf("concurrent source-tree read failed")
					return
				}
				independent := []byte(fmt.Sprintf("row-%d-%d\n", worker, iteration))
				parsed, err := Parse(independent, Options{})
				if err != nil {
					errorsFound <- fmt.Errorf("independent parse failed: %w", err)
					return
				}
				if parsed.RowCount() != 1 {
					errorsFound <- fmt.Errorf("independent parse returned %d rows", parsed.RowCount())
					return
				}
			}
		}(worker)
	}
	wait.Wait()
	close(errorsFound)
	for err := range errorsFound {
		t.Error(err)
	}
}
