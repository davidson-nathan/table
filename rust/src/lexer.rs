use crate::parser::{LineEnding, LineEndingKind, SourceSpan, SyntaxMetadata};
use crate::{ErrorCategory, Mode, NormalizedLimits, Position, TableError};
use std::io::BufRead;

#[derive(Debug)]
pub(crate) struct RawField {
    pub value: String,
    pub span: SourceSpan,
    pub position: Position,
    pub quoted: bool,
}

#[derive(Debug)]
pub(crate) struct RawRecord {
    pub fields: Vec<RawField>,
    pub span: SourceSpan,
    pub content_end: usize,
    pub position: Position,
}

enum Input<'a> {
    Slice(&'a [u8]),
    Reader {
        reader: Box<dyn BufRead + 'a>,
        bytes: Vec<u8>,
        eof: bool,
    },
}

impl Input<'_> {
    fn byte_at(
        &mut self,
        index: usize,
        limits: NormalizedLimits,
        retain_source: bool,
    ) -> Result<Option<u8>, TableError> {
        match self {
            Self::Slice(bytes) => Ok(bytes.get(index).copied()),
            Self::Reader { reader, bytes, eof } => {
                let target = index
                    .checked_add(1)
                    .ok_or_else(|| TableError::resource("max_input_bytes"))?;
                while bytes.len() < target && !*eof {
                    let available = reader
                        .fill_buf()
                        .map_err(|_| TableError::new(ErrorCategory::IoFailure))?;
                    if available.is_empty() {
                        *eof = true;
                        break;
                    }
                    let input_remaining = limits
                        .max_input_bytes
                        .checked_sub(bytes.len())
                        .ok_or_else(|| TableError::resource("max_input_bytes"))?;
                    if input_remaining == 0 {
                        return Err(TableError::resource("max_input_bytes"));
                    }
                    let retained_remaining = if retain_source {
                        limits
                            .max_retained_source_bytes
                            .checked_sub(bytes.len())
                            .ok_or_else(|| TableError::resource("max_retained_source_bytes"))?
                    } else {
                        input_remaining
                    };
                    if retained_remaining == 0 {
                        return Err(TableError::resource("max_retained_source_bytes"));
                    }
                    let needed = target
                        .checked_sub(bytes.len())
                        .ok_or_else(|| TableError::resource("max_input_bytes"))?;
                    let amount = available
                        .len()
                        .min(needed)
                        .min(input_remaining)
                        .min(retained_remaining);
                    if amount == 0 {
                        return Err(if input_remaining <= retained_remaining {
                            TableError::resource("max_input_bytes")
                        } else {
                            TableError::resource("max_retained_source_bytes")
                        });
                    }
                    bytes
                        .try_reserve(amount)
                        .map_err(|_| TableError::resource("max_input_bytes"))?;
                    bytes.extend_from_slice(&available[..amount]);
                    reader.consume(amount);
                }
                Ok(bytes.get(index).copied())
            }
        }
    }

    fn into_bytes(self) -> Result<Vec<u8>, TableError> {
        match self {
            Self::Slice(source) => {
                let mut bytes = Vec::new();
                bytes
                    .try_reserve_exact(source.len())
                    .map_err(|_| TableError::resource("max_retained_source_bytes"))?;
                bytes.extend_from_slice(source);
                Ok(bytes)
            }
            Self::Reader { bytes, .. } => Ok(bytes),
        }
    }
}

pub(crate) struct Lexer<'a> {
    source: Input<'a>,
    index: usize,
    line: usize,
    column: usize,
    mode: Mode,
    limits: NormalizedLimits,
    keep_metadata: bool,
    total_fields: usize,
    total_cell_bytes: usize,
    metadata_units: usize,
    record_index: usize,
    bom: bool,
    syntax: SyntaxMetadata,
}

impl<'a> Lexer<'a> {
    pub fn new(
        source: &'a [u8],
        mode: Mode,
        limits: NormalizedLimits,
        keep_metadata: bool,
    ) -> Self {
        Self::with_input(Input::Slice(source), mode, limits, keep_metadata)
    }

    pub fn new_reader<R: BufRead + 'a>(
        reader: R,
        mode: Mode,
        limits: NormalizedLimits,
        keep_metadata: bool,
    ) -> Self {
        Self::with_input(
            Input::Reader {
                reader: Box::new(reader),
                bytes: Vec::new(),
                eof: false,
            },
            mode,
            limits,
            keep_metadata,
        )
    }

    fn with_input(
        source: Input<'a>,
        mode: Mode,
        limits: NormalizedLimits,
        keep_metadata: bool,
    ) -> Self {
        Self {
            source,
            index: 0,
            line: 1,
            column: 1,
            mode,
            limits,
            keep_metadata,
            total_fields: 0,
            total_cell_bytes: 0,
            metadata_units: 0,
            record_index: 0,
            bom: false,
            syntax: SyntaxMetadata::default(),
        }
    }

    pub fn into_parts(
        self,
        retain_source: bool,
    ) -> Result<(SyntaxMetadata, bool, Option<Vec<u8>>), TableError> {
        let source = if retain_source {
            Some(self.source.into_bytes()?)
        } else {
            None
        };
        Ok((self.syntax, self.bom, source))
    }

    pub fn next_record(&mut self) -> Result<Option<RawRecord>, TableError> {
        if self.index == 0 && self.leading_bom()? {
            self.charge_metadata("max_syntax_metadata_units")?;
            self.bom = true;
            self.syntax.bom = Some(SourceSpan {
                byte_offset: 0,
                byte_length: 3,
            });
            self.index = 3;
            self.column = self
                .column
                .checked_add(1)
                .ok_or_else(|| TableError::resource("max_input_bytes"))?;
        }
        if self.byte_at(0)?.is_none() {
            return Ok(None);
        }

        let record_position = self.position(0);
        let record_start = self.index;
        if self.byte_at(0)? == Some(b'\n') {
            return Err(self.source_error(ErrorCategory::InvalidRecord, 1, None, None));
        }
        if self.byte_at(0)? == Some(b'\r') {
            let width = if self.byte_at(1)? == Some(b'\n') {
                2
            } else {
                1
            };
            return Err(self.source_error(ErrorCategory::InvalidRecord, width, None, None));
        }

        let mut fields = Vec::new();
        loop {
            let field_index = fields.len();
            if fields.len() >= self.limits.max_fields_per_record {
                return Err(TableError::resource("max_fields_per_record"));
            }
            let field = self.lex_field(field_index, &fields)?;
            let delimiter = self.delimiter();
            match field.ending {
                FieldEnding::Delimiter => {
                    self.commit_field(&mut fields, field.raw)?;
                    self.consume_scalar(delimiter as char, 1)?;
                }
                FieldEnding::LineEnding { width, kind } => {
                    self.commit_field(&mut fields, field.raw)?;
                    let content_end = self.index;
                    self.record_line_ending(width, kind)?;
                    self.commit_record_boundary()?;
                    let end = self.index;
                    self.record_index = self
                        .record_index
                        .checked_add(1)
                        .ok_or_else(|| TableError::resource("max_records"))?;
                    return Ok(Some(RawRecord {
                        fields,
                        span: SourceSpan {
                            byte_offset: record_start,
                            byte_length: end
                                .checked_sub(record_start)
                                .ok_or_else(|| TableError::resource("max_input_bytes"))?,
                        },
                        content_end,
                        position: record_position,
                    }));
                }
                FieldEnding::Eof => {
                    self.commit_field(&mut fields, field.raw)?;
                    let content_end = self.index;
                    self.commit_record_boundary()?;
                    let end = self.index;
                    self.record_index = self
                        .record_index
                        .checked_add(1)
                        .ok_or_else(|| TableError::resource("max_records"))?;
                    return Ok(Some(RawRecord {
                        fields,
                        span: SourceSpan {
                            byte_offset: record_start,
                            byte_length: end
                                .checked_sub(record_start)
                                .ok_or_else(|| TableError::resource("max_input_bytes"))?,
                        },
                        content_end,
                        position: record_position,
                    }));
                }
            }
        }
    }

    fn lex_field(
        &mut self,
        field_index: usize,
        committed_fields: &[RawField],
    ) -> Result<PendingField, TableError> {
        let start = self.index;
        let start_position = self.position(0);
        let mut value = String::new();
        let mut field_bytes = 0usize;
        let quoted = self.byte_at(0)? == Some(b'"');

        if quoted {
            self.consume_scalar('"', 1)?;
            loop {
                if self.byte_at(0)?.is_none() {
                    return Err(self.source_error(
                        ErrorCategory::UnterminatedQuotedField,
                        0,
                        Some(self.record_index),
                        Some(field_index),
                    ));
                }
                let current = self.decode_current(Some(field_index))?;
                match current {
                    Decoded::Scalar('"', _) => {
                        if self.byte_at(1)? == Some(b'"') {
                            self.charge_metadata("max_syntax_metadata_units")?;
                            if self.keep_metadata {
                                self.syntax.doubled_quotes.try_reserve(1).map_err(|_| {
                                    TableError::resource("max_syntax_metadata_units")
                                })?;
                                self.syntax.doubled_quotes.push(SourceSpan {
                                    byte_offset: self.index,
                                    byte_length: 2,
                                });
                            }
                            self.append_scalar(&mut value, '"', 1, &mut field_bytes)?;
                            self.consume_scalar('"', 1)?;
                            self.consume_scalar('"', 1)?;
                        } else {
                            let quote_end = self
                                .index
                                .checked_add(1)
                                .ok_or_else(|| TableError::resource("max_input_bytes"))?;
                            self.consume_scalar('"', 1)?;
                            let end = self.field_follower(
                                field_index,
                                value,
                                start,
                                start_position,
                                quote_end,
                            )?;
                            return Ok(end);
                        }
                    }
                    Decoded::Scalar('\n', width) => {
                        self.charge_line_ending(width, LineEndingKind::Lf)?;
                        self.append_scalar(&mut value, '\n', 1, &mut field_bytes)?;
                        self.consume_newline(width)?;
                    }
                    Decoded::Scalar('\r', _) => {
                        if self.byte_at(1)? != Some(b'\n') {
                            return Err(self.source_error(
                                ErrorCategory::InvalidRecord,
                                1,
                                Some(self.record_index),
                                Some(field_index),
                            ));
                        }
                        self.charge_line_ending(2, LineEndingKind::CrLf)?;
                        self.append_scalar(&mut value, '\n', 1, &mut field_bytes)?;
                        self.consume_newline(2)?;
                    }
                    Decoded::Scalar(character, width) => {
                        if self.forbidden_control(character) {
                            return Err(self.source_error(
                                ErrorCategory::InvalidControl,
                                width,
                                Some(self.record_index),
                                Some(field_index),
                            ));
                        }
                        self.append_scalar(&mut value, character, width, &mut field_bytes)?;
                        self.consume_scalar(character, width)?;
                    }
                }
            }
        }

        loop {
            if self.byte_at(0)?.is_none() {
                if committed_fields.is_empty() && value.is_empty() {
                    return Err(self.source_error(ErrorCategory::InvalidRecord, 0, None, None));
                }
                return Ok(PendingField {
                    raw: RawField {
                        value,
                        span: SourceSpan {
                            byte_offset: start,
                            byte_length: self
                                .index
                                .checked_sub(start)
                                .ok_or_else(|| TableError::resource("max_input_bytes"))?,
                        },
                        position: start_position,
                        quoted: false,
                    },
                    ending: FieldEnding::Eof,
                });
            }
            let current = self.decode_current(Some(field_index))?;
            match current {
                Decoded::Scalar(character, _) if character as u32 == self.delimiter() as u32 => {
                    return Ok(PendingField {
                        raw: RawField {
                            value,
                            span: SourceSpan {
                                byte_offset: start,
                                byte_length: self
                                    .index
                                    .checked_sub(start)
                                    .ok_or_else(|| TableError::resource("max_input_bytes"))?,
                            },
                            position: start_position,
                            quoted: false,
                        },
                        ending: FieldEnding::Delimiter,
                    });
                }
                Decoded::Scalar('"', width) => {
                    return Err(self.source_error(
                        ErrorCategory::InvalidQuote,
                        width,
                        Some(self.record_index),
                        Some(field_index),
                    ));
                }
                Decoded::Scalar('\n', _) => {
                    if committed_fields.is_empty() && value.is_empty() {
                        return Err(self.source_error(ErrorCategory::InvalidRecord, 1, None, None));
                    }
                    return Ok(PendingField {
                        raw: RawField {
                            value,
                            span: SourceSpan {
                                byte_offset: start,
                                byte_length: self
                                    .index
                                    .checked_sub(start)
                                    .ok_or_else(|| TableError::resource("max_input_bytes"))?,
                            },
                            position: start_position,
                            quoted: false,
                        },
                        ending: FieldEnding::LineEnding {
                            width: 1,
                            kind: LineEndingKind::Lf,
                        },
                    });
                }
                Decoded::Scalar('\r', _) => {
                    if self.byte_at(1)? != Some(b'\n') {
                        return Err(self.source_error(
                            ErrorCategory::InvalidRecord,
                            1,
                            Some(self.record_index),
                            Some(field_index),
                        ));
                    }
                    if committed_fields.is_empty() && value.is_empty() {
                        return Err(self.source_error(ErrorCategory::InvalidRecord, 2, None, None));
                    }
                    return Ok(PendingField {
                        raw: RawField {
                            value,
                            span: SourceSpan {
                                byte_offset: start,
                                byte_length: self
                                    .index
                                    .checked_sub(start)
                                    .ok_or_else(|| TableError::resource("max_input_bytes"))?,
                            },
                            position: start_position,
                            quoted: false,
                        },
                        ending: FieldEnding::LineEnding {
                            width: 2,
                            kind: LineEndingKind::CrLf,
                        },
                    });
                }
                Decoded::Scalar(character, width) => {
                    if self.forbidden_control(character) {
                        return Err(self.source_error(
                            ErrorCategory::InvalidControl,
                            width,
                            Some(self.record_index),
                            Some(field_index),
                        ));
                    }
                    self.append_scalar(&mut value, character, width, &mut field_bytes)?;
                    self.consume_scalar(character, width)?;
                }
            }
        }
    }

    fn field_follower(
        &mut self,
        field_index: usize,
        value: String,
        start: usize,
        start_position: Position,
        quoted_end: usize,
    ) -> Result<PendingField, TableError> {
        if self.byte_at(0)?.is_none() {
            self.charge_metadata("max_syntax_metadata_units")?;
            if self.keep_metadata {
                self.syntax
                    .quotes
                    .try_reserve(1)
                    .map_err(|_| TableError::resource("max_syntax_metadata_units"))?;
                self.syntax.quotes.push(SourceSpan {
                    byte_offset: start,
                    byte_length: quoted_end
                        .checked_sub(start)
                        .ok_or_else(|| TableError::resource("max_input_bytes"))?,
                });
            }
            return self.pending_quoted(value, start, start_position, FieldEnding::Eof);
        }
        let follower = self.decode_current(Some(field_index))?;
        let ending = match follower {
            Decoded::Scalar(character, _) if character as u32 == self.delimiter() as u32 => {
                FieldEnding::Delimiter
            }
            Decoded::Scalar('\n', _) => FieldEnding::LineEnding {
                width: 1,
                kind: LineEndingKind::Lf,
            },
            Decoded::Scalar('\r', _) => {
                if self.byte_at(1)? != Some(b'\n') {
                    return Err(self.source_error(
                        ErrorCategory::InvalidRecord,
                        1,
                        Some(self.record_index),
                        Some(field_index),
                    ));
                }
                FieldEnding::LineEnding {
                    width: 2,
                    kind: LineEndingKind::CrLf,
                }
            }
            _ => {
                return Err(self.source_error(
                    ErrorCategory::InvalidQuote,
                    follower.width(),
                    Some(self.record_index),
                    Some(field_index),
                ));
            }
        };
        self.charge_metadata("max_syntax_metadata_units")?;
        if self.keep_metadata {
            self.syntax
                .quotes
                .try_reserve(1)
                .map_err(|_| TableError::resource("max_syntax_metadata_units"))?;
            let quote_length = quoted_end
                .checked_sub(start)
                .ok_or_else(|| TableError::resource("max_input_bytes"))?;
            self.syntax.quotes.push(SourceSpan {
                byte_offset: start,
                byte_length: quote_length,
            });
        }
        Ok(PendingField {
            raw: RawField {
                value,
                span: SourceSpan {
                    byte_offset: start,
                    byte_length: quoted_end
                        .checked_sub(start)
                        .ok_or_else(|| TableError::resource("max_input_bytes"))?,
                },
                position: start_position,
                quoted: true,
            },
            ending,
        })
    }

    fn pending_quoted(
        &self,
        value: String,
        start: usize,
        start_position: Position,
        ending: FieldEnding,
    ) -> Result<PendingField, TableError> {
        Ok(PendingField {
            raw: RawField {
                value,
                span: SourceSpan {
                    byte_offset: start,
                    byte_length: self
                        .index
                        .checked_sub(start)
                        .ok_or_else(|| TableError::resource("max_input_bytes"))?,
                },
                position: start_position,
                quoted: true,
            },
            ending,
        })
    }

    fn commit_field(
        &mut self,
        fields: &mut Vec<RawField>,
        field: RawField,
    ) -> Result<(), TableError> {
        let next_count = fields
            .len()
            .checked_add(1)
            .ok_or_else(|| TableError::resource("max_fields_per_record"))?;
        if next_count > self.limits.max_fields_per_record {
            return Err(TableError::resource("max_fields_per_record"));
        }
        let total = self
            .total_fields
            .checked_add(1)
            .ok_or_else(|| TableError::resource("max_total_fields"))?;
        if total > self.limits.max_total_fields {
            return Err(TableError::resource("max_total_fields"));
        }
        self.total_fields = total;
        self.charge_metadata("max_syntax_metadata_units")?;
        fields
            .try_reserve(1)
            .map_err(|_| TableError::resource("max_fields_per_record"))?;
        fields.push(field);
        Ok(())
    }

    fn append_scalar(
        &mut self,
        value: &mut String,
        character: char,
        byte_width: usize,
        field_bytes: &mut usize,
    ) -> Result<(), TableError> {
        let next_field = field_bytes
            .checked_add(byte_width)
            .ok_or_else(|| TableError::resource("max_cell_bytes"))?;
        if next_field > self.limits.max_cell_bytes {
            return Err(TableError::resource("max_cell_bytes"));
        }
        let next_total = self
            .total_cell_bytes
            .checked_add(byte_width)
            .ok_or_else(|| TableError::resource("max_total_cell_bytes"))?;
        if next_total > self.limits.max_total_cell_bytes {
            return Err(TableError::resource("max_total_cell_bytes"));
        }
        value
            .try_reserve(byte_width)
            .map_err(|_| TableError::resource("max_cell_bytes"))?;
        value.push(character);
        *field_bytes = next_field;
        self.total_cell_bytes = next_total;
        Ok(())
    }

    fn decode_current(&mut self, field: Option<usize>) -> Result<Decoded, TableError> {
        let first = match self.byte_at(0)? {
            Some(value) => value,
            None => {
                return Err(self.source_error(
                    ErrorCategory::InvalidUtf8,
                    0,
                    Some(self.record_index),
                    field,
                ))
            }
        };
        if first < 0x80 {
            return Ok(Decoded::Scalar(first as char, 1));
        }
        let (width, second_min, second_max, initial) = match first {
            0xC2..=0xDF => (2usize, 0x80, 0xBF, (first & 0x1F) as u32),
            0xE0 => (3, 0xA0, 0xBF, (first & 0x0F) as u32),
            0xE1..=0xEC | 0xEE..=0xEF => (3, 0x80, 0xBF, (first & 0x0F) as u32),
            0xED => (3, 0x80, 0x9F, (first & 0x0F) as u32),
            0xF0 => (4, 0x90, 0xBF, (first & 0x07) as u32),
            0xF1..=0xF3 => (4, 0x80, 0xBF, (first & 0x07) as u32),
            0xF4 => (4, 0x80, 0x8F, (first & 0x07) as u32),
            _ => {
                return Err(self.source_error(
                    ErrorCategory::InvalidUtf8,
                    1,
                    Some(self.record_index),
                    field,
                ));
            }
        };
        let second = match self.byte_at(1)? {
            Some(value) if (second_min..=second_max).contains(&value) => value,
            _ => {
                return Err(self.source_error(
                    ErrorCategory::InvalidUtf8,
                    1,
                    Some(self.record_index),
                    field,
                ));
            }
        };
        let mut scalar = (initial << 6) | u32::from(second & 0x3F);
        for offset in 2..width {
            let byte = match self.byte_at(offset)? {
                Some(value) if (0x80..=0xBF).contains(&value) => value,
                _ => {
                    return Err(self.source_error(
                        ErrorCategory::InvalidUtf8,
                        1,
                        Some(self.record_index),
                        field,
                    ));
                }
            };
            scalar = (scalar << 6) | u32::from(byte & 0x3F);
        }
        let character = char::from_u32(scalar).ok_or_else(|| {
            self.source_error(
                ErrorCategory::InvalidUtf8,
                1,
                Some(self.record_index),
                field,
            )
        })?;
        Ok(Decoded::Scalar(character, width))
    }

    fn forbidden_control(&self, character: char) -> bool {
        let value = character as u32;
        (value <= 0x1F && !(character == '\t' && self.mode == Mode::Tsv))
            || value == 0x7F
            || (character == '\t' && self.mode == Mode::Csv)
    }

    fn delimiter(&self) -> u8 {
        self.mode.delimiter().unwrap_or(b',')
    }

    fn byte_at(&mut self, relative_offset: usize) -> Result<Option<u8>, TableError> {
        let offset = self
            .index
            .checked_add(relative_offset)
            .ok_or_else(|| TableError::resource("max_input_bytes"))?;
        self.source.byte_at(offset, self.limits, self.keep_metadata)
    }

    fn leading_bom(&mut self) -> Result<bool, TableError> {
        if self.byte_at(0)? != Some(0xEF) || self.byte_at(1)? != Some(0xBB) {
            return Ok(false);
        }
        Ok(self.byte_at(2)? == Some(0xBF))
    }

    fn consume_scalar(&mut self, _character: char, width: usize) -> Result<(), TableError> {
        self.index = self
            .index
            .checked_add(width)
            .ok_or_else(|| TableError::resource("max_input_bytes"))?;
        self.column = self
            .column
            .checked_add(1)
            .ok_or_else(|| TableError::resource("max_input_bytes"))?;
        Ok(())
    }

    fn consume_newline(&mut self, width: usize) -> Result<(), TableError> {
        self.index = self
            .index
            .checked_add(width)
            .ok_or_else(|| TableError::resource("max_input_bytes"))?;
        self.line = self
            .line
            .checked_add(1)
            .ok_or_else(|| TableError::resource("max_input_bytes"))?;
        self.column = 1;
        Ok(())
    }

    fn record_line_ending(&mut self, width: usize, kind: LineEndingKind) -> Result<(), TableError> {
        self.charge_line_ending(width, kind)?;
        self.consume_newline(width)
    }

    fn charge_line_ending(&mut self, width: usize, kind: LineEndingKind) -> Result<(), TableError> {
        self.charge_metadata("max_syntax_metadata_units")?;
        if self.keep_metadata {
            self.syntax
                .line_endings
                .try_reserve(1)
                .map_err(|_| TableError::resource("max_syntax_metadata_units"))?;
            self.syntax.line_endings.push(LineEnding {
                span: SourceSpan {
                    byte_offset: self.index,
                    byte_length: width,
                },
                kind,
                position: self.position(width),
            });
        }
        Ok(())
    }

    fn commit_record_boundary(&mut self) -> Result<(), TableError> {
        self.charge_metadata("max_syntax_metadata_units")
    }

    fn charge_metadata(&mut self, limit: &'static str) -> Result<(), TableError> {
        if !self.keep_metadata {
            return Ok(());
        }
        let units = self
            .metadata_units
            .checked_add(1)
            .ok_or_else(|| TableError::resource(limit))?;
        if units > self.limits.max_syntax_metadata_units {
            return Err(TableError::resource(limit));
        }
        self.metadata_units = units;
        Ok(())
    }

    fn position(&self, byte_length: usize) -> Position {
        Position {
            byte_offset: self.index,
            byte_length,
            line: self.line,
            column: self.column,
        }
    }

    fn source_error(
        &self,
        category: ErrorCategory,
        byte_length: usize,
        record: Option<usize>,
        field: Option<usize>,
    ) -> TableError {
        TableError::new(category)
            .with_position(self.position(byte_length))
            .with_context(record, field)
    }
}

enum Decoded {
    Scalar(char, usize),
}

impl Decoded {
    fn width(&self) -> usize {
        match self {
            Self::Scalar(_, width) => *width,
        }
    }
}

struct PendingField {
    raw: RawField,
    ending: FieldEnding,
}

enum FieldEnding {
    Delimiter,
    LineEnding { width: usize, kind: LineEndingKind },
    Eof,
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lexes_quoted_fields_and_retains_original_line_endings() {
        let source = b"a,\"b,c\"\r\n";
        let limits = crate::Limits::defaults()
            .normalized()
            .expect("finite limits");
        let mut lexer = Lexer::new(source, Mode::Csv, limits, true);
        let record = lexer
            .next_record()
            .expect("record lexes")
            .expect("record exists");
        assert_eq!(record.fields.len(), 2);
        assert_eq!(record.fields[0].value, "a");
        assert_eq!(record.fields[1].value, "b,c");
        assert_eq!(record.fields[1].span.byte_length, 5);
        assert_eq!(record.span.byte_length, source.len());
        assert!(lexer.next_record().expect("eof").is_none());
        let (syntax, has_bom, retained) = lexer.into_parts(true).expect("CST metadata");
        assert!(!has_bom);
        assert_eq!(retained.as_deref(), Some(source.as_slice()));
        assert_eq!(syntax.line_endings.len(), 1);
        assert_eq!(syntax.line_endings[0].kind, LineEndingKind::CrLf);
    }
}
