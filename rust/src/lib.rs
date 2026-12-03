//! Independent CSV and TSV parsing with semantic and source-preserving APIs.

mod lexer;
mod parser;

use std::fmt;
use std::fs::File;
use std::io::{BufRead, BufReader};
use std::path::Path;

pub use parser::SourceSpan;

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(u8)]
pub enum Mode {
    #[default]
    Csv = 0,
    Tsv = 1,
    Auto = 2,
}

impl Mode {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Csv => "csv",
            Self::Tsv => "tsv",
            Self::Auto => "auto",
        }
    }

    pub(crate) fn delimiter(self) -> Option<u8> {
        match self {
            Self::Csv => Some(b','),
            Self::Tsv => Some(b'\t'),
            Self::Auto => None,
        }
    }
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(u8)]
pub enum HeaderMode {
    #[default]
    Absent = 0,
    Present = 1,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(u8)]
pub enum RaggedPolicy {
    #[default]
    Error = 0,
    PadEmpty = 1,
    Truncate = 2,
}

impl RaggedPolicy {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Error => "error",
            Self::PadEmpty => "pad-empty",
            Self::Truncate => "truncate",
        }
    }
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct Limits {
    pub max_input_bytes: i64,
    pub max_records: i64,
    pub max_data_rows: i64,
    pub max_fields_per_record: i64,
    pub max_total_fields: i64,
    pub max_columns: i64,
    pub max_header_bytes: i64,
    pub max_cell_bytes: i64,
    pub max_total_cell_bytes: i64,
    pub max_retained_source_bytes: i64,
    pub max_syntax_metadata_units: i64,
    pub max_diagnostics: i64,
    pub max_diagnostic_bytes: i64,
    pub max_canonical_output_bytes: i64,
}

impl Limits {
    pub const fn defaults() -> Self {
        Self {
            max_input_bytes: 16_777_216,
            max_records: 1_000_000,
            max_data_rows: 1_000_000,
            max_fields_per_record: 16_384,
            max_total_fields: 16_777_216,
            max_columns: 16_384,
            max_header_bytes: 1_048_576,
            max_cell_bytes: 1_048_576,
            max_total_cell_bytes: 67_108_864,
            max_retained_source_bytes: 16_777_216,
            max_syntax_metadata_units: 16_777_216,
            max_diagnostics: 1,
            max_diagnostic_bytes: 65_536,
            max_canonical_output_bytes: 67_108_864,
        }
    }

    pub(crate) fn normalized(self) -> Result<NormalizedLimits, TableError> {
        let defaults = Self::defaults();
        let values = [
            (
                "max_input_bytes",
                self.max_input_bytes,
                defaults.max_input_bytes,
            ),
            ("max_records", self.max_records, defaults.max_records),
            ("max_data_rows", self.max_data_rows, defaults.max_data_rows),
            (
                "max_fields_per_record",
                self.max_fields_per_record,
                defaults.max_fields_per_record,
            ),
            (
                "max_total_fields",
                self.max_total_fields,
                defaults.max_total_fields,
            ),
            ("max_columns", self.max_columns, defaults.max_columns),
            (
                "max_header_bytes",
                self.max_header_bytes,
                defaults.max_header_bytes,
            ),
            (
                "max_cell_bytes",
                self.max_cell_bytes,
                defaults.max_cell_bytes,
            ),
            (
                "max_total_cell_bytes",
                self.max_total_cell_bytes,
                defaults.max_total_cell_bytes,
            ),
            (
                "max_retained_source_bytes",
                self.max_retained_source_bytes,
                defaults.max_retained_source_bytes,
            ),
            (
                "max_syntax_metadata_units",
                self.max_syntax_metadata_units,
                defaults.max_syntax_metadata_units,
            ),
            (
                "max_diagnostics",
                self.max_diagnostics,
                defaults.max_diagnostics,
            ),
            (
                "max_diagnostic_bytes",
                self.max_diagnostic_bytes,
                defaults.max_diagnostic_bytes,
            ),
            (
                "max_canonical_output_bytes",
                self.max_canonical_output_bytes,
                defaults.max_canonical_output_bytes,
            ),
        ];
        let mut normalized = [0usize; 14];
        for (index, (name, value, default)) in values.into_iter().enumerate() {
            if value < 0 {
                return Err(TableError::new(ErrorCategory::InvalidMode).with_actual(name));
            }
            let value = if value == 0 { default } else { value };
            normalized[index] = usize::try_from(value).map_err(|_| TableError::resource(name))?;
        }
        Ok(NormalizedLimits {
            max_input_bytes: normalized[0],
            max_records: normalized[1],
            max_data_rows: normalized[2],
            max_fields_per_record: normalized[3],
            max_total_fields: normalized[4],
            max_columns: normalized[5],
            max_header_bytes: normalized[6],
            max_cell_bytes: normalized[7],
            max_total_cell_bytes: normalized[8],
            max_retained_source_bytes: normalized[9],
            max_syntax_metadata_units: normalized[10],
            max_diagnostics: normalized[11],
            max_diagnostic_bytes: normalized[12],
            max_canonical_output_bytes: normalized[13],
        })
    }
}

#[derive(Clone, Copy, Debug)]
pub(crate) struct NormalizedLimits {
    pub max_input_bytes: usize,
    pub max_records: usize,
    pub max_data_rows: usize,
    pub max_fields_per_record: usize,
    pub max_total_fields: usize,
    pub max_columns: usize,
    pub max_header_bytes: usize,
    pub max_cell_bytes: usize,
    pub max_total_cell_bytes: usize,
    pub max_retained_source_bytes: usize,
    pub max_syntax_metadata_units: usize,
    pub max_diagnostics: usize,
    pub max_diagnostic_bytes: usize,
    pub max_canonical_output_bytes: usize,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct Options {
    pub mode: Mode,
    pub header: HeaderMode,
    pub ragged: RaggedPolicy,
    pub limits: Limits,
}

impl Options {
    pub const fn defaults() -> Self {
        Self {
            mode: Mode::Csv,
            header: HeaderMode::Absent,
            ragged: RaggedPolicy::Error,
            limits: Limits::defaults(),
        }
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ErrorCategory {
    InvalidUtf8,
    InvalidMode,
    UnexpectedToken,
    InvalidQuote,
    UnterminatedQuotedField,
    InvalidControl,
    InvalidRecord,
    InvalidHeader,
    DuplicateColumn,
    InvalidRowWidth,
    ResourceLimit,
    UnsupportedRepresentation,
    IoFailure,
    OutputFailure,
}

impl ErrorCategory {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::InvalidUtf8 => "invalid-utf8",
            Self::InvalidMode => "invalid-mode",
            Self::UnexpectedToken => "unexpected-token",
            Self::InvalidQuote => "invalid-quote",
            Self::UnterminatedQuotedField => "unterminated-quoted-field",
            Self::InvalidControl => "invalid-control",
            Self::InvalidRecord => "invalid-record",
            Self::InvalidHeader => "invalid-header",
            Self::DuplicateColumn => "duplicate-column",
            Self::InvalidRowWidth => "invalid-row-width",
            Self::ResourceLimit => "resource-limit",
            Self::UnsupportedRepresentation => "unsupported-representation",
            Self::IoFailure => "io-failure",
            Self::OutputFailure => "output-failure",
        }
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Position {
    pub byte_offset: usize,
    pub byte_length: usize,
    pub line: usize,
    pub column: usize,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct TableError {
    category: ErrorCategory,
    position: Option<Position>,
    record: Option<usize>,
    field: Option<usize>,
    limit: Option<&'static str>,
    expected_width: Option<usize>,
    actual_width: Option<usize>,
    first_occurrence: Option<Position>,
    expected: Option<&'static str>,
    actual: Option<&'static str>,
    detail: Option<String>,
}

impl TableError {
    pub(crate) fn new(category: ErrorCategory) -> Self {
        Self {
            category,
            position: None,
            record: None,
            field: None,
            limit: None,
            expected_width: None,
            actual_width: None,
            first_occurrence: None,
            expected: None,
            actual: None,
            detail: None,
        }
    }

    pub(crate) fn resource(limit: &'static str) -> Self {
        Self::new(ErrorCategory::ResourceLimit).with_limit(limit)
    }

    pub(crate) fn with_position(mut self, position: Position) -> Self {
        self.position = Some(position);
        self
    }

    pub(crate) fn with_context(mut self, record: Option<usize>, field: Option<usize>) -> Self {
        self.record = record;
        self.field = field;
        self
    }

    pub(crate) fn with_limit(mut self, limit: &'static str) -> Self {
        self.limit = Some(limit);
        self
    }

    pub(crate) fn with_widths(mut self, expected: usize, actual: usize) -> Self {
        self.expected_width = Some(expected);
        self.actual_width = Some(actual);
        self
    }

    pub(crate) fn with_first_occurrence(mut self, position: Position) -> Self {
        self.first_occurrence = Some(position);
        self
    }

    pub(crate) fn with_expected_actual(
        mut self,
        expected: &'static str,
        actual: &'static str,
    ) -> Self {
        self.expected = Some(expected);
        self.actual = Some(actual);
        self
    }

    pub(crate) fn with_actual(mut self, actual: &'static str) -> Self {
        self.actual = Some(actual);
        self
    }

    pub(crate) fn with_detail(mut self, detail: String) -> Self {
        self.detail = Some(detail);
        self
    }

    pub fn category(&self) -> ErrorCategory {
        self.category
    }

    pub fn position(&self) -> Option<Position> {
        self.position
    }

    pub fn record(&self) -> Option<usize> {
        self.record
    }

    pub fn field(&self) -> Option<usize> {
        self.field
    }

    pub fn limit(&self) -> Option<&'static str> {
        self.limit
    }

    pub fn expected_width(&self) -> Option<usize> {
        self.expected_width
    }

    pub fn actual_width(&self) -> Option<usize> {
        self.actual_width
    }

    pub fn first_occurrence(&self) -> Option<Position> {
        self.first_occurrence
    }

    pub fn expected(&self) -> Option<&'static str> {
        self.expected
    }

    pub fn actual(&self) -> Option<&'static str> {
        self.actual
    }

    pub fn detail(&self) -> Option<&str> {
        self.detail.as_deref()
    }

    pub(crate) fn diagnostic_size(&self) -> Option<usize> {
        let mut size = 0usize;
        add_diagnostic_line(&mut size, "category", self.category.as_str().len())?;
        if let Some(position) = self.position {
            add_diagnostic_line(&mut size, "byte_offset", decimal_len(position.byte_offset))?;
            add_diagnostic_line(&mut size, "byte_length", decimal_len(position.byte_length))?;
            add_diagnostic_line(&mut size, "line", decimal_len(position.line))?;
            add_diagnostic_line(&mut size, "column", decimal_len(position.column))?;
        }
        if let Some(value) = self.record {
            add_diagnostic_line(&mut size, "record", decimal_len(value))?;
        }
        if let Some(value) = self.field {
            add_diagnostic_line(&mut size, "field", decimal_len(value))?;
        }
        if let Some(limit) = self.limit {
            add_diagnostic_line(&mut size, "limit", limit.len())?;
        }
        if let Some(value) = self.expected_width {
            add_diagnostic_line(&mut size, "expected_width", decimal_len(value))?;
        }
        if let Some(value) = self.actual_width {
            add_diagnostic_line(&mut size, "actual_width", decimal_len(value))?;
        }
        if let Some(position) = self.first_occurrence {
            add_diagnostic_line(
                &mut size,
                "first_byte_offset",
                decimal_len(position.byte_offset),
            )?;
            add_diagnostic_line(
                &mut size,
                "first_byte_length",
                decimal_len(position.byte_length),
            )?;
            add_diagnostic_line(&mut size, "first_line", decimal_len(position.line))?;
            add_diagnostic_line(&mut size, "first_column", decimal_len(position.column))?;
        }
        if let Some(expected) = self.expected {
            add_diagnostic_line(&mut size, "expected", expected.len())?;
        }
        if let Some(actual) = self.actual {
            add_diagnostic_line(&mut size, "actual", actual.len())?;
        }
        if let Some(detail) = &self.detail {
            add_diagnostic_line(&mut size, "message", detail.len())?;
        }
        Some(size)
    }
}

fn decimal_len(mut value: usize) -> usize {
    let mut len = 1usize;
    while value >= 10 {
        value /= 10;
        len += 1;
    }
    len
}

fn add_diagnostic_line(size: &mut usize, key: &str, value_length: usize) -> Option<()> {
    *size = size
        .checked_add(key.len())?
        .checked_add(1)?
        .checked_add(value_length)?
        .checked_add(1)?;
    Some(())
}

impl fmt::Display for TableError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}", self.category.as_str())?;
        if let Some(limit) = self.limit {
            write!(f, " (limit {limit})")?;
        }
        if let Some(detail) = &self.detail {
            write!(f, ": {detail}")?;
        }
        Ok(())
    }
}

impl std::error::Error for TableError {}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct SynthesizedCell {
    pub row: usize,
    pub column: usize,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct DiscardedField {
    pub row: usize,
    pub column: usize,
    pub source_field: usize,
}

#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub struct RaggedMetadata {
    pub synthesized: Vec<SynthesizedCell>,
    pub discarded: Vec<DiscardedField>,
}

#[derive(Debug, Eq, PartialEq)]
pub struct Table {
    pub(crate) mode: Mode,
    pub(crate) header_present: bool,
    pub(crate) columns: Vec<String>,
    pub(crate) rows: Vec<Vec<String>>,
    pub(crate) column_count: usize,
    pub(crate) ragged: RaggedPolicy,
    pub(crate) metadata: RaggedMetadata,
    pub(crate) published: bool,
}

impl Table {
    pub fn mode(&self) -> Mode {
        self.mode
    }

    pub fn header_present(&self) -> bool {
        self.header_present
    }

    pub fn column_count(&self) -> usize {
        self.column_count
    }

    pub fn column_names(&self) -> &[String] {
        &self.columns
    }

    pub fn column_index(&self, name: &str) -> Option<usize> {
        if !self.header_present {
            return None;
        }
        self.columns.iter().position(|column| column == name)
    }

    pub fn row_count(&self) -> usize {
        self.rows.len()
    }

    pub fn row_width(&self, row: usize) -> Option<usize> {
        self.rows.get(row).map(Vec::len)
    }

    pub fn row(&self, row: usize) -> Option<&[String]> {
        self.rows.get(row).map(Vec::as_slice)
    }

    pub fn cell(&self, row: usize, column: usize) -> Option<&str> {
        self.rows.get(row)?.get(column).map(String::as_str)
    }

    pub fn ragged_policy(&self) -> RaggedPolicy {
        self.ragged
    }

    pub fn ragged_metadata(&self) -> &RaggedMetadata {
        &self.metadata
    }

    pub fn canonical_bytes(&self, limits: Limits) -> Result<Vec<u8>, TableError> {
        let normalized = limits.normalized()?;
        let result = if !self.published {
            Err(TableError::new(ErrorCategory::UnsupportedRepresentation))
        } else {
            parser::canonical_bytes(self, normalized)
        };
        apply_diagnostic_budget(result, normalized)
    }

    pub fn equal_content(&self, other: &Self) -> bool {
        self.header_present == other.header_present
            && self.columns == other.columns
            && self.rows == other.rows
    }

    pub fn equal_format(&self, other: &Self) -> bool {
        self.equal_content(other) && self.mode == other.mode
    }

    pub fn equal_policy(&self, other: &Self) -> bool {
        self.equal_content(other) && self.ragged == other.ragged && self.metadata == other.metadata
    }

    pub fn equal_full(&self, other: &Self) -> bool {
        self.equal_format(other) && self.equal_policy(other)
    }
}

#[derive(Debug, Eq, PartialEq)]
pub struct SourceTree {
    pub(crate) table: Table,
    pub(crate) source: Vec<u8>,
    pub(crate) has_bom: bool,
    pub(crate) records: Vec<parser::RecordMetadata>,
    pub(crate) syntax: parser::SyntaxMetadata,
}

impl SourceTree {
    pub fn table(&self) -> &Table {
        &self.table
    }

    pub fn identity_bytes(&self) -> &[u8] {
        &self.source
    }

    pub fn has_bom(&self) -> bool {
        self.has_bom
    }

    pub fn source_length(&self) -> usize {
        self.source.len()
    }

    pub fn record_span(&self, record: usize) -> Option<SourceSpan> {
        self.records.get(record).map(|metadata| metadata.span)
    }

    pub fn field_span(&self, record: usize, field: usize) -> Option<SourceSpan> {
        self.records
            .get(record)?
            .fields
            .get(field)
            .map(|metadata| metadata.span)
    }

    pub fn cell_span(&self, row: usize, column: usize) -> Option<SourceSpan> {
        self.table.cell(row, column)?;
        let record = row.checked_add(usize::from(self.table.header_present))?;
        self.field_span(record, column)
    }
}

pub fn default_limits() -> Limits {
    Limits::defaults()
}

pub fn default_options() -> Options {
    Options::defaults()
}

pub fn parse(data: &[u8], options: Options) -> Result<Table, TableError> {
    let normalized = validate_options(options)?;
    let limits = normalized.limits;
    if data.len() > limits.max_input_bytes {
        return apply_diagnostic_budget(Err(TableError::resource("max_input_bytes")), limits);
    }
    let result = parser::parse(data, normalized, false);
    apply_diagnostic_budget(result, limits)
}

pub fn parse_lossless(data: &[u8], options: Options) -> Result<SourceTree, TableError> {
    let normalized = validate_options(options)?;
    let limits = normalized.limits;
    if data.len() > limits.max_input_bytes {
        return apply_diagnostic_budget(Err(TableError::resource("max_input_bytes")), limits);
    }
    if data.len() > limits.max_retained_source_bytes {
        return apply_diagnostic_budget(
            Err(TableError::resource("max_retained_source_bytes")),
            limits,
        );
    }
    let result = parser::parse_lossless(data, normalized);
    apply_diagnostic_budget(result, limits)
}

pub fn parse_reader<R: BufRead>(reader: R, options: Options) -> Result<Table, TableError> {
    let normalized = validate_options(options)?;
    let limits = normalized.limits;
    let result = parser::parse_reader(reader, normalized);
    apply_diagnostic_budget(result, limits)
}

pub fn parse_reader_lossless<R: BufRead>(
    reader: R,
    options: Options,
) -> Result<SourceTree, TableError> {
    let normalized = validate_options(options)?;
    let limits = normalized.limits;
    let result = parser::parse_reader_lossless(reader, normalized);
    apply_diagnostic_budget(result, limits)
}

pub fn parse_file(path: impl AsRef<Path>, options: Options) -> Result<Table, TableError> {
    let (normalized, mode) = validate_file_options(path.as_ref(), options)?;
    let file = match File::open(path) {
        Ok(file) => file,
        Err(_) => {
            return apply_diagnostic_budget(
                Err(TableError::new(ErrorCategory::IoFailure)),
                normalized.limits,
            )
        }
    };
    let resolved_options = Options { mode, ..options };
    let validated = validate_options(resolved_options)?;
    apply_diagnostic_budget(
        parser::parse_reader(BufReader::new(file), validated),
        normalized.limits,
    )
}

pub fn parse_file_lossless(
    path: impl AsRef<Path>,
    options: Options,
) -> Result<SourceTree, TableError> {
    let (normalized, mode) = validate_file_options(path.as_ref(), options)?;
    let file = match File::open(path) {
        Ok(file) => file,
        Err(_) => {
            return apply_diagnostic_budget(
                Err(TableError::new(ErrorCategory::IoFailure)),
                normalized.limits,
            )
        }
    };
    let resolved_options = Options { mode, ..options };
    let validated = validate_options(resolved_options)?;
    apply_diagnostic_budget(
        parser::parse_reader_lossless(BufReader::new(file), validated),
        normalized.limits,
    )
}

pub fn unmarshal(data: &[u8], destination: &mut Table, options: Options) -> Result<(), TableError> {
    let parsed = parse(data, options)?;
    *destination = parsed;
    Ok(())
}

pub fn marshal(table: Option<&Table>, options: Options) -> Result<Vec<u8>, TableError> {
    let limits = options.limits.normalized()?;
    let result = (|| {
        let mode = options.mode;
        if mode == Mode::Auto {
            return Err(TableError::new(ErrorCategory::InvalidMode));
        }
        let table =
            table.ok_or_else(|| TableError::new(ErrorCategory::UnsupportedRepresentation))?;
        if !table.published {
            return Err(TableError::new(ErrorCategory::UnsupportedRepresentation));
        }
        if table.mode != mode {
            return Err(TableError::new(ErrorCategory::InvalidMode));
        }
        parser::canonical_bytes(table, limits)
    })();
    apply_diagnostic_budget(result, limits)
}

#[derive(Debug)]
pub(crate) struct ValidatedOptions {
    pub mode: Mode,
    pub header: HeaderMode,
    pub ragged: RaggedPolicy,
    pub limits: NormalizedLimits,
}

fn validate_options(options: Options) -> Result<ValidatedOptions, TableError> {
    let limits = options.limits.normalized()?;
    if options.mode == Mode::Auto {
        return apply_diagnostic_budget(Err(TableError::new(ErrorCategory::InvalidMode)), limits);
    }
    Ok(ValidatedOptions {
        mode: options.mode,
        header: options.header,
        ragged: options.ragged,
        limits,
    })
}

fn validate_file_options(
    path: &Path,
    options: Options,
) -> Result<(ValidatedOptions, Mode), TableError> {
    let limits = options.limits.normalized()?;
    let mode = if options.mode == Mode::Auto {
        match path.extension().and_then(|extension| extension.to_str()) {
            Some(extension) if extension.eq_ignore_ascii_case("csv") => Mode::Csv,
            Some(extension) if extension.eq_ignore_ascii_case("tsv") => Mode::Tsv,
            _ => {
                return apply_diagnostic_budget(
                    Err(TableError::new(ErrorCategory::InvalidMode)),
                    limits,
                )
            }
        }
    } else {
        options.mode
    };
    Ok((
        ValidatedOptions {
            mode,
            header: options.header,
            ragged: options.ragged,
            limits,
        },
        mode,
    ))
}

fn apply_diagnostic_budget<T>(
    result: Result<T, TableError>,
    limits: NormalizedLimits,
) -> Result<T, TableError> {
    match result {
        Ok(value) => Ok(value),
        Err(error) => {
            if error.limit == Some("max_diagnostic_bytes") {
                return Err(error);
            }
            let over_count = limits.max_diagnostics == 0;
            let over_bytes = error
                .diagnostic_size()
                .map(|size| size > limits.max_diagnostic_bytes)
                .unwrap_or(true);
            if over_count || over_bytes {
                Err(TableError::resource("max_diagnostic_bytes"))
            } else {
                Err(error)
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{self, BufReader, Cursor, Read};

    fn options(mode: Mode, header: HeaderMode, ragged: RaggedPolicy) -> Options {
        Options {
            mode,
            header,
            ragged,
            ..Options::default()
        }
    }

    #[test]
    fn defaults_are_finite_and_zero_values_match() {
        assert_eq!(default_options().limits, Limits::defaults());
        let table = parse(b"a,b\n", Options::default()).expect("zero options parse");
        assert_eq!(table.row_count(), 1);
        assert_eq!(table.column_count(), 2);
    }

    #[test]
    fn parser_keeps_ast_and_identity_separate() {
        let source = b"\xef\xbb\xbfa,b\r\n1,2";
        let tree = parse_lossless(
            source,
            options(Mode::Csv, HeaderMode::Present, RaggedPolicy::Error),
        )
        .expect("lossless parse");
        assert_eq!(tree.identity_bytes(), source);
        assert_eq!(
            tree.table()
                .canonical_bytes(Limits::default())
                .expect("encode"),
            b"a,b\n1,2\n"
        );
        assert_eq!(
            tree.record_span(0),
            Some(SourceSpan {
                byte_offset: 3,
                byte_length: 5
            })
        );
    }

    #[test]
    fn reader_stops_at_bounded_input_and_preserves_exact_boundary() {
        let mut exact = Limits::default();
        exact.max_input_bytes = 3;
        let parsed = parse_reader(
            BufReader::new(Cursor::new(b"a,b".to_vec())),
            Options {
                limits: exact,
                ..Options::default()
            },
        );
        assert!(parsed.is_ok());

        let mut over = Limits::default();
        over.max_input_bytes = 2;
        let error = parse_reader(
            BufReader::new(Cursor::new(b"a,b".to_vec())),
            Options {
                limits: over,
                ..Options::default()
            },
        )
        .expect_err("input limit");
        assert_eq!(error.limit(), Some("max_input_bytes"));
    }

    #[test]
    fn unmarshal_does_not_replace_on_failure() {
        let mut table = parse(b"a,b", Options::default()).expect("initial table");
        let before = table
            .canonical_bytes(Limits::default())
            .expect("initial canonical value");
        assert!(unmarshal(b"\"bad", &mut table, Options::default()).is_err());
        assert_eq!(
            table
                .canonical_bytes(Limits::default())
                .expect("canonical value after failure"),
            before
        );
    }

    #[test]
    fn reader_io_errors_are_structured() {
        struct BrokenReader;
        impl Read for BrokenReader {
            fn read(&mut self, _buffer: &mut [u8]) -> io::Result<usize> {
                Err(io::Error::new(io::ErrorKind::Other, "failure"))
            }
        }
        impl BufRead for BrokenReader {
            fn fill_buf(&mut self) -> io::Result<&[u8]> {
                Err(io::Error::new(io::ErrorKind::Other, "failure"))
            }
            fn consume(&mut self, _amount: usize) {}
        }
        let error = parse_reader(BrokenReader, Options::default()).expect_err("io error");
        assert_eq!(error.category(), ErrorCategory::IoFailure);
    }

    #[test]
    fn reader_stops_at_a_committed_row_error() {
        struct FailingAfterPrefix {
            prefix: &'static [u8],
            position: usize,
        }
        impl Read for FailingAfterPrefix {
            fn read(&mut self, buffer: &mut [u8]) -> io::Result<usize> {
                let available = self.fill_buf()?;
                let length = available.len().min(buffer.len());
                buffer[..length].copy_from_slice(&available[..length]);
                self.consume(length);
                Ok(length)
            }
        }
        impl BufRead for FailingAfterPrefix {
            fn fill_buf(&mut self) -> io::Result<&[u8]> {
                if self.position == self.prefix.len() {
                    return Err(io::Error::new(io::ErrorKind::Other, "read after row"));
                }
                Ok(&self.prefix[self.position..])
            }
            fn consume(&mut self, amount: usize) {
                self.position = self.position.saturating_add(amount).min(self.prefix.len());
            }
        }
        let error = parse_reader(
            FailingAfterPrefix {
                prefix: b"a,b\n1\n",
                position: 0,
            },
            Options::default(),
        )
        .expect_err("row width precedes the next read");
        assert_eq!(error.category(), ErrorCategory::InvalidRowWidth);
    }

    #[test]
    fn lossless_source_and_metadata_limits_accept_exact_boundaries() {
        let mut limits = Limits::default();
        limits.max_retained_source_bytes = 1;
        limits.max_syntax_metadata_units = 2;
        let tree = parse_lossless(
            b"a",
            Options {
                limits,
                ..Options::default()
            },
        )
        .expect("exact retention and metadata budgets");
        assert_eq!(tree.identity_bytes(), b"a");
        assert_eq!(
            tree.field_span(0, 0),
            Some(SourceSpan {
                byte_offset: 0,
                byte_length: 1
            })
        );

        let mut exceeded = limits;
        exceeded.max_syntax_metadata_units = 1;
        let error = parse_lossless(
            b"a",
            Options {
                limits: exceeded,
                ..Options::default()
            },
        )
        .expect_err("metadata limit");
        assert_eq!(error.limit(), Some("max_syntax_metadata_units"));
    }

    #[test]
    fn mode_auto_is_file_only_and_filename_resolution_is_case_insensitive() {
        let error = parse(
            b"x",
            Options {
                mode: Mode::Auto,
                ..Options::default()
            },
        )
        .expect_err("auto byte mode");
        assert_eq!(error.category(), ErrorCategory::InvalidMode);
        assert_eq!(
            validate_file_options(
                Path::new("table.CsV"),
                Options {
                    mode: Mode::Auto,
                    ..Options::default()
                }
            )
            .map(|(_, mode)| mode),
            Ok(Mode::Csv)
        );
        assert_eq!(
            validate_file_options(
                Path::new("table.unknown"),
                Options {
                    mode: Mode::Auto,
                    ..Options::default()
                }
            )
            .unwrap_err()
            .category(),
            ErrorCategory::InvalidMode
        );
    }

    #[test]
    fn marshal_validates_representation_and_concrete_mode() {
        let missing = marshal(None, Options::default()).expect_err("missing table");
        assert_eq!(missing.category(), ErrorCategory::UnsupportedRepresentation);
        let tsv = parse(
            b"a\tb",
            Options {
                mode: Mode::Tsv,
                ..Options::default()
            },
        )
        .expect("TSV table");
        let mismatch = marshal(Some(&tsv), Options::default()).expect_err("mode mismatch");
        assert_eq!(mismatch.category(), ErrorCategory::InvalidMode);
        let encoded = marshal(
            Some(&tsv),
            Options {
                mode: Mode::Tsv,
                ..Options::default()
            },
        )
        .expect("matching mode");
        assert_eq!(encoded, b"a\tb\n");
    }

    #[test]
    fn canonical_output_limit_is_checked_before_output_is_returned() {
        let table = parse(b"value", Options::default()).expect("table");
        let mut limits = Limits::default();
        limits.max_canonical_output_bytes = 5;
        let error = table
            .canonical_bytes(limits)
            .expect_err("canonical output limit");
        assert_eq!(error.limit(), Some("max_canonical_output_bytes"));
        assert_eq!(table.cell(0, 0), Some("value"));
    }
}
