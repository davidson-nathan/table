package table

import "testing"

func TestDefaultsAndZeroOptions(t *testing.T) {
	defaults := DefaultOptions()
	zero, err := Parse([]byte("a\n"), Options{})
	if err != nil {
		t.Fatal(err)
	}
	withDefaults, err := Parse([]byte("a\n"), defaults)
	if err != nil {
		t.Fatal(err)
	}
	if !zero.EqualFull(withDefaults) || defaults.Mode != ModeCsv || defaults.Header != HeaderAbsent || defaults.Ragged != RaggedError {
		t.Fatal("zero options do not match the documented defaults")
	}
	if got := DefaultLimits(); got.MaxInputBytes != 16777216 || got.MaxRecords != 1000000 || got.MaxDataRows != 1000000 || got.MaxFieldsPerRecord != 16384 || got.MaxTotalFields != 16777216 || got.MaxColumns != 16384 || got.MaxHeaderBytes != 1048576 || got.MaxCellBytes != 1048576 || got.MaxTotalCellBytes != 67108864 || got.MaxRetainedSourceBytes != 16777216 || got.MaxSyntaxMetadataUnits != 16777216 || got.MaxDiagnostics != 1 || got.MaxDiagnosticBytes != 65536 || got.MaxCanonicalOutputBytes != 67108864 {
		t.Fatal("published finite limit defaults changed")
	}
}

func TestOptionsRejectInvalidModesAndLimits(t *testing.T) {
	for _, opts := range []Options{
		{Mode: ModeAuto},
		{Mode: Mode(255)},
		{Header: HeaderMode(255)},
		{Ragged: RaggedPolicy(255)},
		{Limits: Limits{MaxInputBytes: -1}},
	} {
		_, err := Parse([]byte("ignored"), opts)
		if err == nil {
			t.Fatal("invalid options were accepted")
		}
	}
	tbl, err := Parse([]byte("x\n"), Options{})
	if err != nil {
		t.Fatal(err)
	}
	_, err = tbl.CanonicalBytes(Limits{MaxCanonicalOutputBytes: -1})
	assertErrorCategory(t, err, CategoryResourceLimit)
	if value, ok := asTableError(err).Limit(); !ok || value != "max_canonical_output_bytes" {
		t.Fatalf("unexpected limit diagnostic: %q, %t", value, ok)
	}
	_, err = Marshal(nil, Options{Mode: ModeAuto, Limits: Limits{MaxCanonicalOutputBytes: -1}})
	assertResourceLimit(t, err, "max_canonical_output_bytes")
}

func TestAutoModeIsFileOnly(t *testing.T) {
	_, err := Parse([]byte("a\n"), Options{Mode: ModeAuto})
	assertErrorCategory(t, err, CategoryInvalidMode)
	_, err = ParseReader(nil, Options{Mode: ModeAuto})
	assertErrorCategory(t, err, CategoryInvalidMode)
}

func TestInvalidOptionsAreRejectedBeforeReaderAccess(t *testing.T) {
	reader := &countingReader{data: []byte("value\n")}
	_, err := ParseReader(reader, Options{Mode: ModeAuto})
	assertErrorCategory(t, err, CategoryInvalidMode)
	if reader.readBytes != 0 {
		t.Fatal("reader was accessed before mode validation")
	}

	reader = &countingReader{data: []byte("value\n")}
	_, err = ParseReader(reader, Options{Limits: Limits{MaxInputBytes: -1}})
	assertErrorCategory(t, err, CategoryResourceLimit)
	if reader.readBytes != 0 {
		t.Fatal("reader was accessed before limit validation")
	}
}
