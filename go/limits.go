package table

type Limits struct {
	MaxInputBytes           int64
	MaxRecords              int64
	MaxDataRows             int64
	MaxFieldsPerRecord      int64
	MaxTotalFields          int64
	MaxColumns              int64
	MaxHeaderBytes          int64
	MaxCellBytes            int64
	MaxTotalCellBytes       int64
	MaxRetainedSourceBytes  int64
	MaxSyntaxMetadataUnits  int64
	MaxDiagnostics          int64
	MaxDiagnosticBytes      int64
	MaxCanonicalOutputBytes int64
}

func DefaultLimits() Limits {
	return Limits{
		MaxInputBytes:           16777216,
		MaxRecords:              1000000,
		MaxDataRows:             1000000,
		MaxFieldsPerRecord:      16384,
		MaxTotalFields:          16777216,
		MaxColumns:              16384,
		MaxHeaderBytes:          1048576,
		MaxCellBytes:            1048576,
		MaxTotalCellBytes:       67108864,
		MaxRetainedSourceBytes:  16777216,
		MaxSyntaxMetadataUnits:  16777216,
		MaxDiagnostics:          1,
		MaxDiagnosticBytes:      65536,
		MaxCanonicalOutputBytes: 67108864,
	}
}

func normalizeLimits(in Limits) (Limits, *Error) {
	out := in
	defaults := DefaultLimits()
	values := []*int64{
		&out.MaxInputBytes,
		&out.MaxRecords,
		&out.MaxDataRows,
		&out.MaxFieldsPerRecord,
		&out.MaxTotalFields,
		&out.MaxColumns,
		&out.MaxHeaderBytes,
		&out.MaxCellBytes,
		&out.MaxTotalCellBytes,
		&out.MaxRetainedSourceBytes,
		&out.MaxSyntaxMetadataUnits,
		&out.MaxDiagnostics,
		&out.MaxDiagnosticBytes,
		&out.MaxCanonicalOutputBytes,
	}
	defaultValues := []int64{
		defaults.MaxInputBytes,
		defaults.MaxRecords,
		defaults.MaxDataRows,
		defaults.MaxFieldsPerRecord,
		defaults.MaxTotalFields,
		defaults.MaxColumns,
		defaults.MaxHeaderBytes,
		defaults.MaxCellBytes,
		defaults.MaxTotalCellBytes,
		defaults.MaxRetainedSourceBytes,
		defaults.MaxSyntaxMetadataUnits,
		defaults.MaxDiagnostics,
		defaults.MaxDiagnosticBytes,
		defaults.MaxCanonicalOutputBytes,
	}
	keys := []string{
		"max_input_bytes",
		"max_records",
		"max_data_rows",
		"max_fields_per_record",
		"max_total_fields",
		"max_columns",
		"max_header_bytes",
		"max_cell_bytes",
		"max_total_cell_bytes",
		"max_retained_source_bytes",
		"max_syntax_metadata_units",
		"max_diagnostics",
		"max_diagnostic_bytes",
		"max_canonical_output_bytes",
	}
	for i, value := range values {
		if *value < 0 {
			return Limits{}, resourceError(keys[i])
		}
		if *value == 0 {
			*value = defaultValues[i]
		}
	}
	return out, nil
}

func limitValue(l Limits, key string) int64 {
	switch key {
	case "max_input_bytes":
		return l.MaxInputBytes
	case "max_records":
		return l.MaxRecords
	case "max_data_rows":
		return l.MaxDataRows
	case "max_fields_per_record":
		return l.MaxFieldsPerRecord
	case "max_total_fields":
		return l.MaxTotalFields
	case "max_columns":
		return l.MaxColumns
	case "max_header_bytes":
		return l.MaxHeaderBytes
	case "max_cell_bytes":
		return l.MaxCellBytes
	case "max_total_cell_bytes":
		return l.MaxTotalCellBytes
	case "max_retained_source_bytes":
		return l.MaxRetainedSourceBytes
	case "max_syntax_metadata_units":
		return l.MaxSyntaxMetadataUnits
	case "max_diagnostics":
		return l.MaxDiagnostics
	case "max_diagnostic_bytes":
		return l.MaxDiagnosticBytes
	case "max_canonical_output_bytes":
		return l.MaxCanonicalOutputBytes
	default:
		return 0
	}
}
