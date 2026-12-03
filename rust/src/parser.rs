use crate::lexer::{Lexer, RawField, RawRecord};
use crate::{
    DiscardedField, ErrorCategory, HeaderMode, Mode, NormalizedLimits, Position, RaggedMetadata,
    RaggedPolicy, SourceTree, SynthesizedCell, Table, TableError,
};
use std::io::BufRead;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct SourceSpan {
    pub byte_offset: usize,
    pub byte_length: usize,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub(crate) enum LineEndingKind {
    Lf,
    CrLf,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub(crate) struct LineEnding {
    pub span: SourceSpan,
    pub kind: LineEndingKind,
    pub position: Position,
}

#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub(crate) struct SyntaxMetadata {
    pub bom: Option<SourceSpan>,
    pub quotes: Vec<SourceSpan>,
    pub doubled_quotes: Vec<SourceSpan>,
    pub line_endings: Vec<LineEnding>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub(crate) struct FieldMetadata {
    pub span: SourceSpan,
    pub position: Position,
    pub quoted: bool,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub(crate) struct RecordMetadata {
    pub span: SourceSpan,
    pub fields: Vec<FieldMetadata>,
    pub position: Position,
}

pub(crate) fn parse(
    source: &[u8],
    options: crate::ValidatedOptions,
    keep_metadata: bool,
) -> Result<Table, TableError> {
    let lexer = Lexer::new(source, options.mode, options.limits, keep_metadata);
    parse_lexer(lexer, options, keep_metadata).map(|(table, _, _, _, _)| table)
}

pub(crate) fn parse_lossless(
    source: &[u8],
    options: crate::ValidatedOptions,
) -> Result<SourceTree, TableError> {
    let lexer = Lexer::new(source, options.mode, options.limits, true);
    let (table, records, syntax, has_bom, retained_source) = parse_lexer(lexer, options, true)?;
    let retained_source =
        retained_source.ok_or_else(|| TableError::new(ErrorCategory::UnsupportedRepresentation))?;
    Ok(SourceTree {
        table,
        source: retained_source,
        has_bom,
        records,
        syntax,
    })
}

pub(crate) fn parse_reader<'a, R: BufRead + 'a>(
    reader: R,
    options: crate::ValidatedOptions,
) -> Result<Table, TableError> {
    let lexer = Lexer::new_reader(reader, options.mode, options.limits, false);
    parse_lexer(lexer, options, false).map(|(table, _, _, _, _)| table)
}

pub(crate) fn parse_reader_lossless<'a, R: BufRead + 'a>(
    reader: R,
    options: crate::ValidatedOptions,
) -> Result<SourceTree, TableError> {
    let lexer = Lexer::new_reader(reader, options.mode, options.limits, true);
    let (table, records, syntax, has_bom, retained_source) = parse_lexer(lexer, options, true)?;
    let retained_source =
        retained_source.ok_or_else(|| TableError::new(ErrorCategory::UnsupportedRepresentation))?;
    Ok(SourceTree {
        table,
        source: retained_source,
        has_bom,
        records,
        syntax,
    })
}

#[allow(clippy::type_complexity)]
fn parse_lexer(
    mut lexer: Lexer<'_>,
    options: crate::ValidatedOptions,
    keep_metadata: bool,
) -> Result<
    (
        Table,
        Vec<RecordMetadata>,
        SyntaxMetadata,
        bool,
        Option<Vec<u8>>,
    ),
    TableError,
> {
    let mut columns = Vec::new();
    let mut rows = Vec::new();
    let mut records = Vec::new();
    let mut metadata = RaggedMetadata::default();
    let mut column_count = None;
    let mut records_committed = 0usize;

    while let Some(mut raw_record) = lexer.next_record()? {
        let next_records = records_committed
            .checked_add(1)
            .ok_or_else(|| TableError::resource("max_records"))?;
        if next_records > options.limits.max_records {
            return Err(TableError::resource("max_records"));
        }
        let is_header = options.header == HeaderMode::Present && records_committed == 0;
        if is_header {
            if raw_record.span.byte_length > options.limits.max_header_bytes {
                return Err(TableError::resource("max_header_bytes"));
            }
        }

        if keep_metadata {
            records
                .try_reserve(1)
                .map_err(|_| TableError::resource("max_syntax_metadata_units"))?;
            let mut fields = Vec::new();
            fields
                .try_reserve_exact(raw_record.fields.len())
                .map_err(|_| TableError::resource("max_syntax_metadata_units"))?;
            for field in &raw_record.fields {
                fields.push(FieldMetadata {
                    span: field.span,
                    position: field.position,
                    quoted: field.quoted,
                });
            }
            records.push(RecordMetadata {
                span: raw_record.span,
                fields,
                position: raw_record.position,
            });
        }

        if is_header {
            if raw_record.fields.len() > options.limits.max_columns {
                return Err(TableError::resource("max_columns"));
            }
            for (index, field) in raw_record.fields.iter().enumerate() {
                if field.value.is_empty() {
                    return Err(TableError::new(ErrorCategory::InvalidHeader)
                        .with_position(Position {
                            byte_offset: field.span.byte_offset,
                            byte_length: field.span.byte_length,
                            line: field.position.line,
                            column: field.position.column,
                        })
                        .with_context(Some(0), Some(index)));
                }
                for first in &raw_record.fields[..index] {
                    if first.value == field.value {
                        return Err(TableError::new(ErrorCategory::DuplicateColumn)
                            .with_position(Position {
                                byte_offset: field.span.byte_offset,
                                byte_length: field.span.byte_length,
                                line: field.position.line,
                                column: field.position.column,
                            })
                            .with_context(Some(0), Some(index))
                            .with_first_occurrence(Position {
                                byte_offset: first.span.byte_offset,
                                byte_length: first.span.byte_length,
                                line: first.position.line,
                                column: first.position.column,
                            }));
                    }
                }
            }
            columns
                .try_reserve_exact(raw_record.fields.len())
                .map_err(|_| TableError::resource("max_columns"))?;
            for field in raw_record.fields.drain(..) {
                columns.push(field.value);
            }
            column_count = Some(columns.len());
        } else {
            let data_row_index = rows.len();
            let next_rows = data_row_index
                .checked_add(1)
                .ok_or_else(|| TableError::resource("max_data_rows"))?;
            if next_rows > options.limits.max_data_rows {
                return Err(TableError::resource("max_data_rows"));
            }
            let expected = match column_count {
                Some(width) => width,
                None => {
                    let width = raw_record.fields.len();
                    if width > options.limits.max_columns {
                        return Err(TableError::resource("max_columns"));
                    }
                    column_count = Some(width);
                    width
                }
            };
            let actual = raw_record.fields.len();
            if actual != expected {
                match options.ragged {
                    RaggedPolicy::Error => {
                        return Err(row_width_error(
                            &raw_record,
                            records_committed,
                            expected,
                            actual,
                        ));
                    }
                    RaggedPolicy::PadEmpty if actual > expected => {
                        return Err(row_width_error(
                            &raw_record,
                            records_committed,
                            expected,
                            actual,
                        ));
                    }
                    RaggedPolicy::Truncate if actual < expected => {
                        return Err(row_width_error(
                            &raw_record,
                            records_committed,
                            expected,
                            actual,
                        ));
                    }
                    RaggedPolicy::PadEmpty | RaggedPolicy::Truncate => {}
                }
            }
            rows.try_reserve(1)
                .map_err(|_| TableError::resource("max_data_rows"))?;
            let mut row = Vec::new();
            let retained_fields = actual.min(expected);
            row.try_reserve_exact(expected)
                .map_err(|_| TableError::resource("max_total_fields"))?;
            for field_index in 0..retained_fields {
                let field = raw_record
                    .fields
                    .get_mut(field_index)
                    .ok_or_else(|| TableError::new(ErrorCategory::UnsupportedRepresentation))?;
                row.push(std::mem::take(&mut field.value));
            }
            if actual < expected {
                for column in actual..expected {
                    metadata
                        .synthesized
                        .try_reserve(1)
                        .map_err(|_| TableError::resource("max_total_fields"))?;
                    metadata.synthesized.push(SynthesizedCell {
                        row: data_row_index,
                        column,
                    });
                    row.push(String::new());
                }
            }
            if actual > expected {
                for source_field in expected..actual {
                    metadata
                        .discarded
                        .try_reserve(1)
                        .map_err(|_| TableError::resource("max_total_fields"))?;
                    metadata.discarded.push(DiscardedField {
                        row: data_row_index,
                        column: source_field,
                        source_field,
                    });
                }
            }
            rows.push(row);
        }
        records_committed = next_records;
    }

    let header_present = options.header == HeaderMode::Present && records_committed > 0;
    if !header_present {
        columns.clear();
    }
    let table = Table {
        mode: options.mode,
        header_present,
        columns,
        rows,
        column_count: column_count.unwrap_or(0),
        ragged: options.ragged,
        metadata,
        published: true,
    };
    let (syntax, has_bom, retained_source) = lexer.into_parts(keep_metadata)?;
    Ok((table, records, syntax, has_bom, retained_source))
}

fn row_width_error(
    record: &RawRecord,
    record_index: usize,
    expected: usize,
    actual: usize,
) -> TableError {
    let record_end = record
        .span
        .byte_offset
        .checked_add(record.span.byte_length)
        .unwrap_or(usize::MAX);
    let span_end = record
        .content_end
        .max(record.span.byte_offset)
        .min(record_end);
    let byte_length = span_end.checked_sub(record.span.byte_offset).unwrap_or(0);
    let field = if actual > expected {
        Some(expected)
    } else {
        None
    };
    TableError::new(ErrorCategory::InvalidRowWidth)
        .with_position(Position {
            byte_offset: record.span.byte_offset,
            byte_length,
            line: record.position.line,
            column: record.position.column,
        })
        .with_context(Some(record_index), field)
        .with_widths(expected, actual)
}

pub(crate) fn canonical_bytes(
    table: &Table,
    limits: NormalizedLimits,
) -> Result<Vec<u8>, TableError> {
    if table.mode == Mode::Auto {
        return Err(TableError::new(ErrorCategory::InvalidMode));
    }
    validate_table(table)?;
    let delimiter = table
        .mode
        .delimiter()
        .ok_or_else(|| TableError::new(ErrorCategory::InvalidMode))?;
    let record_count = table
        .rows
        .len()
        .checked_add(usize::from(table.header_present))
        .ok_or_else(|| TableError::resource("max_canonical_output_bytes"))?;
    if record_count == 0 {
        return Ok(Vec::new());
    }

    let mut length = record_count;
    for record_index in 0..record_count {
        let fields = semantic_record(table, record_index)?;
        if fields.len() > 1 {
            length = length
                .checked_add(fields.len() - 1)
                .ok_or_else(|| TableError::resource("max_canonical_output_bytes"))?;
        }
        for (column, value) in fields.iter().enumerate() {
            validate_semantic_string(value, table.mode)?;
            let quote = should_quote(
                value,
                table.mode,
                fields.len() == 1,
                record_index == 0 && column == 0,
            );
            let mut field_length = value.len();
            if quote {
                field_length = field_length
                    .checked_add(2)
                    .ok_or_else(|| TableError::resource("max_canonical_output_bytes"))?;
                let quotes = value.chars().filter(|character| *character == '"').count();
                field_length = field_length
                    .checked_add(quotes)
                    .ok_or_else(|| TableError::resource("max_canonical_output_bytes"))?;
            }
            length = length
                .checked_add(field_length)
                .ok_or_else(|| TableError::resource("max_canonical_output_bytes"))?;
        }
    }
    if length > limits.max_canonical_output_bytes {
        return Err(TableError::resource("max_canonical_output_bytes"));
    }

    let mut output = Vec::new();
    output
        .try_reserve_exact(length)
        .map_err(|_| TableError::resource("max_canonical_output_bytes"))?;
    for record_index in 0..record_count {
        let fields = semantic_record(table, record_index)?;
        for (column, value) in fields.iter().enumerate() {
            if column > 0 {
                output.push(delimiter);
            }
            encode_field(
                &mut output,
                value,
                table.mode,
                fields.len() == 1,
                record_index == 0 && column == 0,
            );
        }
        output.push(b'\n');
    }
    Ok(output)
}

fn semantic_record<'a>(table: &'a Table, index: usize) -> Result<&'a [String], TableError> {
    if table.header_present && index == 0 {
        Ok(&table.columns)
    } else {
        let row_index = index - usize::from(table.header_present);
        table
            .rows
            .get(row_index)
            .map(Vec::as_slice)
            .ok_or_else(|| TableError::new(ErrorCategory::UnsupportedRepresentation))
    }
}

fn validate_table(table: &Table) -> Result<(), TableError> {
    if table.header_present {
        if table.columns.is_empty() || table.columns.len() != table.column_count {
            return Err(TableError::new(ErrorCategory::UnsupportedRepresentation));
        }
        for (index, column) in table.columns.iter().enumerate() {
            if column.is_empty()
                || table.columns[..index]
                    .iter()
                    .any(|previous| previous == column)
            {
                return Err(TableError::new(ErrorCategory::UnsupportedRepresentation));
            }
        }
    } else if !table.columns.is_empty() {
        return Err(TableError::new(ErrorCategory::UnsupportedRepresentation));
    }
    if table.rows.iter().any(|row| row.len() != table.column_count) {
        return Err(TableError::new(ErrorCategory::UnsupportedRepresentation));
    }
    Ok(())
}

fn validate_semantic_string(value: &str, mode: Mode) -> Result<(), TableError> {
    for character in value.chars() {
        let scalar = character as u32;
        if (scalar <= 0x1F && character != '\n' && !(character == '\t' && mode == Mode::Tsv))
            || scalar == 0x7F
            || character == '\r'
            || (character == '\t' && mode == Mode::Csv)
        {
            return Err(TableError::new(ErrorCategory::InvalidControl));
        }
    }
    Ok(())
}

fn should_quote(value: &str, mode: Mode, singleton: bool, first_field: bool) -> bool {
    let delimiter = mode.delimiter().unwrap_or(b',') as char;
    singleton && value.is_empty()
        || value
            .chars()
            .any(|character| character == delimiter || character == '"' || character == '\n')
        || (first_field && value.starts_with('\u{feff}'))
}

fn encode_field(output: &mut Vec<u8>, value: &str, mode: Mode, singleton: bool, first_field: bool) {
    if !should_quote(value, mode, singleton, first_field) {
        output.extend_from_slice(value.as_bytes());
        return;
    }
    output.push(b'"');
    for character in value.chars() {
        if character == '"' {
            output.extend_from_slice(b"\"\"");
        } else {
            let mut buffer = [0u8; 4];
            output.extend_from_slice(character.encode_utf8(&mut buffer).as_bytes());
        }
    }
    output.push(b'"');
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{parse, HeaderMode, Limits, Options};

    #[test]
    fn empty_records_and_quote_transitions_are_distinct() {
        for source in [b"\n".as_slice(), b"\r\n", b"\n\na"] {
            assert_eq!(
                parse(source, Options::default()).unwrap_err().category(),
                ErrorCategory::InvalidRecord
            );
        }
        let table = parse(b"\"\"\n\"\"\n", Options::default()).expect("explicit empty records");
        assert_eq!(table.row_count(), 2);
        assert_eq!(table.row(0), Some([String::new()].as_slice()));
        assert_eq!(table.row(1).map(<[String]>::len), Some(1));
    }

    #[test]
    fn header_duplicate_errors_retain_both_spans() {
        let error = parse(
            "é,é\n".as_bytes(),
            Options {
                header: HeaderMode::Present,
                ..Options::default()
            },
        )
        .unwrap_err();
        assert_eq!(error.category(), ErrorCategory::DuplicateColumn);
        assert_eq!(
            error.position().map(|position| position.byte_offset),
            Some(3)
        );
        assert_eq!(
            error
                .first_occurrence()
                .map(|position| position.byte_offset),
            Some(0)
        );
    }

    #[test]
    fn canonical_encoder_quotes_empty_bom_and_multiline_values() {
        let table = parse(
            "\"\u{feff}\",x\ny\n".as_bytes(),
            Options {
                ragged: RaggedPolicy::PadEmpty,
                ..Options::default()
            },
        );
        let table = table.expect("valid table");
        let output = canonical_bytes(&table, Limits::defaults().normalized().expect("limits"))
            .expect("canonical output");
        assert_eq!(output, b"\"\xef\xbb\xbf\",x\ny,\n");
    }
}
