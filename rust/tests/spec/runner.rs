// The public error type keeps diagnostics inline without allocating on failure.
#![allow(clippy::result_large_err)]

use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::io::{BufReader, Cursor};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};

use table::{
    parse, parse_file, parse_file_lossless, parse_lossless, parse_reader, parse_reader_lossless,
    ErrorCategory, HeaderMode, Limits, Mode, Options, Position, RaggedPolicy, Table, TableError,
};

const MODES: [&str; 2] = ["csv", "tsv"];
const CATEGORIES: [&str; 4] = ["valid", "invalid", "canonical", "limits"];

#[derive(Clone, Debug)]
struct Case {
    relative_source: String,
    source: PathBuf,
    companions: BTreeMap<String, PathBuf>,
    mode_directory: Mode,
    category: String,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum InputKind {
    Bytes,
    Reader,
    File,
}

#[derive(Clone, Copy, Debug)]
struct CaseOptions {
    input: InputKind,
    mode: Mode,
    header: HeaderMode,
    ragged: RaggedPolicy,
}

#[derive(Clone, Debug, PartialEq)]
enum Json {
    Bool(bool),
    Number(usize),
    String(String),
    Array(Vec<Json>),
    Object(Vec<(String, Json)>),
}

#[derive(Debug, Default)]
struct ExpectedError {
    category: Option<String>,
    position: Option<Position>,
    record: Option<usize>,
    field: Option<usize>,
    limit: Option<String>,
    expected_width: Option<usize>,
    actual_width: Option<usize>,
    first_occurrence: Option<Position>,
    expected: Option<String>,
    actual: Option<String>,
}

#[test]
fn shared_specification_fixtures_are_executed_exactly_once() {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../tests/fixtures/spec");
    let cases = discover(&root).unwrap_or_else(|error| panic!("fixture discovery failed: {error}"));
    assert!(
        !cases.is_empty(),
        "the shared fixture suite must not be empty"
    );
    let mut executed = BTreeSet::new();
    for case in &cases {
        assert!(
            executed.insert(case.relative_source.clone()),
            "fixture executed more than once: {}",
            case.relative_source
        );
        execute_case(case)
            .unwrap_or_else(|error| panic!("fixture {} failed: {error}", case.relative_source));
    }
    assert_eq!(
        executed.len(),
        cases.len(),
        "a discovered fixture was skipped"
    );
}

fn discover(root: &Path) -> Result<Vec<Case>, String> {
    require_exact_directories(root, &MODES)?;
    let mut cases = Vec::new();
    for mode_name in MODES {
        let mode_path = root.join(mode_name);
        require_exact_directories(&mode_path, &CATEGORIES)?;
        let mode = if mode_name == "csv" {
            Mode::Csv
        } else {
            Mode::Tsv
        };
        for category in CATEGORIES {
            let directory = mode_path.join(category);
            let entries = fs::read_dir(&directory)
                .map_err(|error| format!("cannot read {}: {error}", directory.display()))?;
            let mut stems: BTreeMap<String, (Option<PathBuf>, BTreeMap<String, PathBuf>)> =
                BTreeMap::new();
            for entry in entries {
                let entry =
                    entry.map_err(|error| format!("cannot inspect fixture entry: {error}"))?;
                let file_type = entry
                    .file_type()
                    .map_err(|error| format!("cannot inspect fixture type: {error}"))?;
                if !file_type.is_file() {
                    return Err(format!(
                        "nested or non-file entry is not a fixture: {}",
                        entry.path().display()
                    ));
                }
                let name = entry
                    .file_name()
                    .into_string()
                    .map_err(|_| "fixture name is not valid UTF-8".to_owned())?;
                let (stem, suffix) = split_fixture_name(&name, mode_name)?;
                if stem.is_empty() {
                    return Err(format!("empty fixture stem: {name}"));
                }
                let item = stems.entry(stem.to_owned()).or_default();
                let path = entry.path();
                if suffix == "source" {
                    if item.0.replace(path).is_some() {
                        return Err(format!("duplicate source stem: {stem}"));
                    }
                } else if item.1.insert(suffix.to_owned(), path).is_some() {
                    return Err(format!("duplicate companion {suffix} for {stem}"));
                }
            }
            if stems.is_empty() {
                return Err(format!("fixture category is empty: {mode_name}/{category}"));
            }
            for (stem, (source, companions)) in stems {
                let source = source.ok_or_else(|| format!("orphan companion stem: {stem}"))?;
                let required = required_companions(category);
                for suffix in required.iter().copied() {
                    if !companions.contains_key(suffix) {
                        return Err(format!(
                            "missing .{suffix} for {mode_name}/{category}/{stem}"
                        ));
                    }
                }
                if companions
                    .keys()
                    .any(|suffix| !required.contains(&suffix.as_str()))
                {
                    return Err(format!(
                        "unknown or inapplicable companion for {mode_name}/{category}/{stem}"
                    ));
                }
                let source_name = source
                    .file_name()
                    .and_then(|value| value.to_str())
                    .ok_or_else(|| "source filename is not UTF-8".to_owned())?;
                let expected_extension = if mode_name == "csv" { ".csv" } else { ".tsv" };
                if !source_name.ends_with(expected_extension) {
                    return Err(format!("source extension mismatch: {}", source.display()));
                }
                let relative_source = format!("{mode_name}/{category}/{source_name}");
                cases.push(Case {
                    relative_source,
                    source,
                    companions,
                    mode_directory: mode,
                    category: category.to_owned(),
                });
            }
        }
    }
    cases.sort_by(|left, right| {
        left.relative_source
            .as_bytes()
            .cmp(right.relative_source.as_bytes())
    });
    Ok(cases)
}

fn require_exact_directories(parent: &Path, expected: &[&str]) -> Result<(), String> {
    let entries = fs::read_dir(parent)
        .map_err(|error| format!("cannot read {}: {error}", parent.display()))?;
    let mut actual = Vec::new();
    for entry in entries {
        let entry = entry.map_err(|error| format!("cannot inspect directory: {error}"))?;
        let name = entry
            .file_name()
            .into_string()
            .map_err(|_| "directory name is not UTF-8".to_owned())?;
        if !entry
            .file_type()
            .map_err(|error| format!("cannot inspect directory entry: {error}"))?
            .is_dir()
        {
            return Err(format!(
                "unexpected non-directory entry: {}",
                entry.path().display()
            ));
        }
        actual.push(name);
    }
    actual.sort_by(|left, right| left.as_bytes().cmp(right.as_bytes()));
    let mut wanted = expected
        .iter()
        .map(|name| (*name).to_owned())
        .collect::<Vec<_>>();
    wanted.sort_by(|left, right| left.as_bytes().cmp(right.as_bytes()));
    if actual != wanted {
        return Err(format!(
            "directory set mismatch in {}: found {actual:?}, expected {wanted:?}",
            parent.display()
        ));
    }
    Ok(())
}

fn split_fixture_name<'a>(name: &'a str, mode: &str) -> Result<(&'a str, &'static str), String> {
    let source_extension = if mode == "csv" { ".csv" } else { ".tsv" };
    if let Some(stem) = name.strip_suffix(source_extension) {
        return Ok((stem, "source"));
    }
    if name.ends_with(".csv") || name.ends_with(".tsv") {
        return Err(format!("source extension does not match {mode}: {name}"));
    }
    for suffix in [
        ".expected.values",
        ".expected.output",
        ".expected.error",
        ".options",
        ".limits",
    ] {
        if let Some(stem) = name.strip_suffix(suffix) {
            return Ok((
                stem,
                match suffix {
                    ".expected.values" => "expected.values",
                    ".expected.output" => "expected.output",
                    ".expected.error" => "expected.error",
                    ".options" => "options",
                    ".limits" => "limits",
                    _ => return Err("unreachable companion suffix".to_owned()),
                },
            ));
        }
    }
    Err(format!("unknown fixture entry: {name}"))
}

fn required_companions(category: &str) -> Vec<&'static str> {
    match category {
        "valid" | "canonical" => vec!["options", "expected.values", "expected.output"],
        "invalid" => vec!["options", "expected.error"],
        "limits" => vec!["options", "limits", "expected.error"],
        _ => Vec::new(),
    }
}

fn execute_case(case: &Case) -> Result<(), String> {
    let source = fs::read(&case.source)
        .map_err(|error| format!("cannot read source {}: {error}", case.source.display()))?;
    let options = read_options(case)?;
    if case.category == "limits" {
        return execute_limit_case(case, source, options);
    }
    let options_value = to_api_options(options, Limits::default());
    match run_parse(case, &source, options_value, options.input) {
        Ok(table) => {
            if case.category == "invalid" {
                return Err("invalid fixture parsed successfully".to_owned());
            }
            let tree = run_lossless(case, &source, options_value, options.input)
                .map_err(|error| format!("lossless parse failed: {error}"))?;
            if tree.identity_bytes() != source
                || tree.source_length() != source.len()
                || tree.has_bom() != source.starts_with(b"\xef\xbb\xbf")
                || !table.equal_content(tree.table())
            {
                return Err("source identity or semantic view mismatch".to_owned());
            }
            let record_count = tree
                .table()
                .row_count()
                .checked_add(usize::from(tree.table().header_present()))
                .ok_or_else(|| "source record count overflow".to_owned())?;
            for record in 0..record_count {
                let span = tree
                    .record_span(record)
                    .ok_or_else(|| "source record span is missing".to_owned())?;
                if span
                    .byte_offset
                    .checked_add(span.byte_length)
                    .is_none_or(|end| end > source.len())
                {
                    return Err("source record span is out of range".to_owned());
                }
            }
            for row in 0..tree.table().row_count() {
                for column in 0..tree.table().column_count() {
                    let synthesized = tree
                        .table()
                        .ragged_metadata()
                        .synthesized
                        .iter()
                        .any(|event| event.row == row && event.column == column);
                    let span = tree.cell_span(row, column);
                    if synthesized == span.is_some()
                        || span.is_some_and(|span| {
                            span.byte_offset
                                .checked_add(span.byte_length)
                                .is_none_or(|end| end > source.len())
                        })
                    {
                        return Err("cell source mapping mismatch".to_owned());
                    }
                }
            }
            compare_values(&table, &read_companion(case, "expected.values")?)?;
            let expected_output = read_companion(case, "expected.output")?;
            let actual_output = table
                .canonical_bytes(options_value.limits)
                .map_err(|error| format!("canonical encoder failed: {error}"))?;
            if actual_output != expected_output {
                return Err(format!(
                    "canonical output differs: expected {} bytes, received {} bytes",
                    expected_output.len(),
                    actual_output.len()
                ));
            }
            let reparsed = parse(
                &actual_output,
                Options {
                    mode: table.mode(),
                    header: if table.header_present() {
                        HeaderMode::Present
                    } else {
                        HeaderMode::Absent
                    },
                    ragged: options_value.ragged,
                    ..Options::default()
                },
            )
            .map_err(|error| format!("canonical output did not reparse: {error}"))?;
            if !table.equal_content(&reparsed)
                || table.mode() != reparsed.mode()
                || reparsed
                    .canonical_bytes(Limits::default())
                    .map_err(|error| format!("canonical re-encode failed: {error}"))?
                    != actual_output
            {
                return Err("canonical roundtrip or idempotence mismatch".to_owned());
            }
            if case.category == "canonical" {
                execute_canonical_consumer(case, options, &expected_output)?;
            }
            Ok(())
        }
        Err(error) => {
            if case.category != "invalid" {
                return Err(format!("successful fixture failed: {error}"));
            }
            let expected = parse_expected_error(&read_companion(case, "expected.error")?)?;
            compare_error(&expected, &error)
        }
    }
}

fn execute_canonical_consumer(
    case: &Case,
    case_options: CaseOptions,
    canonical_output: &[u8],
) -> Result<(), String> {
    static NEXT_TEMP_FILE: AtomicU64 = AtomicU64::new(0);

    let mut options = to_api_options(case_options, Limits::default());
    if case_options.mode == Mode::Auto && case_options.input != InputKind::File {
        options.mode = case.mode_directory;
    }
    let parse_case = if case_options.input == InputKind::File {
        let extension = if case.mode_directory == Mode::Csv {
            "csv"
        } else {
            "tsv"
        };
        let path = std::env::temp_dir().join(format!(
            "table-spec-{}-{}.{}",
            std::process::id(),
            NEXT_TEMP_FILE.fetch_add(1, Ordering::Relaxed),
            extension
        ));
        fs::write(&path, canonical_output)
            .map_err(|error| format!("cannot write canonical input: {error}"))?;
        let mut parse_case = case.clone();
        parse_case.source = path.clone();
        let result = run_parse(&parse_case, canonical_output, options, case_options.input)
            .map_err(|error| format!("canonical fixture output did not parse: {error}"));
        let cleanup = fs::remove_file(path);
        if let Err(error) = cleanup {
            return Err(format!("cannot remove temporary canonical input: {error}"));
        }
        result?
    } else {
        run_parse(case, canonical_output, options, case_options.input)
            .map_err(|error| format!("canonical fixture output did not parse: {error}"))?
    };
    let expected_values = read_companion(case, "expected.values")?;
    compare_canonical_values(&parse_case, &expected_values)?;
    let reencoded = parse_case
        .canonical_bytes(options.limits)
        .map_err(|error| format!("canonical consumer re-encode failed: {error}"))?;
    if reencoded != canonical_output {
        return Err("canonical consumer re-encode differs from expected.output".to_owned());
    }
    Ok(())
}

fn compare_canonical_values(table: &Table, bytes: &[u8]) -> Result<(), String> {
    let lines = structured_lines(bytes, "expected.values")?;
    let mut expected = Vec::new();
    let mut expected_policy = None;
    for line in lines {
        let mut parts = line.splitn(3, '\t');
        let kind = parts.next().unwrap_or_default();
        let path = parts
            .next()
            .ok_or_else(|| "missing values path".to_owned())?;
        let payload = parts
            .next()
            .ok_or_else(|| "missing values JSON payload".to_owned())?;
        if kind != "table" || path.is_empty() {
            return Err("invalid expected.values record".to_owned());
        }
        let decoded = JsonParser::new(payload).parse()?;
        if path == "/ragged" {
            let Json::Object(members) = decoded else {
                return Err("invalid expected ragged metadata".to_owned());
            };
            expected_policy = members.into_iter().find_map(|(key, value)| {
                if key == "policy" {
                    if let Json::String(policy) = value {
                        return Some(policy);
                    }
                }
                None
            });
        } else {
            expected.push((path.to_owned(), decoded));
        }
    }
    let actual = table_values(table)
        .into_iter()
        .filter(|(path, _)| path != "/ragged")
        .collect::<Vec<_>>();
    if expected != actual {
        return Err("canonical semantic values differ from expected.values".to_owned());
    }
    let ragged = table.ragged_metadata();
    if expected_policy.as_deref() != Some(table.ragged_policy().as_str())
        || !ragged.synthesized.is_empty()
        || !ragged.discarded.is_empty()
    {
        return Err("canonical ragged metadata mismatch".to_owned());
    }
    Ok(())
}

fn execute_limit_case(case: &Case, source: Vec<u8>, options: CaseOptions) -> Result<(), String> {
    let limit_bytes = read_companion(case, "limits")?;
    let (name, value) = parse_limit(&limit_bytes)?;
    let mut limits = Limits::default();
    set_limit(&mut limits, name, value)?;
    let api_options = to_api_options(options, limits);
    let result = if name == "max_canonical_output_bytes" {
        run_parse(case, &source, api_options, options.input)
            .and_then(|table| table.canonical_bytes(limits).map(|_| ()))
    } else if name == "max_retained_source_bytes" || name == "max_syntax_metadata_units" {
        run_lossless(case, &source, api_options, options.input).map(|_| ())
    } else {
        run_parse(case, &source, api_options, options.input).map(|_| ())
    };
    let error = result
        .err()
        .ok_or_else(|| "limit fixture unexpectedly succeeded".to_owned())?;
    if error.category() != ErrorCategory::ResourceLimit || error.limit() != Some(name) {
        return Err(format!(
            "expected resource-limit {name}, received {} {:?}",
            error.category().as_str(),
            error.limit()
        ));
    }
    let expected = parse_expected_error(&read_companion(case, "expected.error")?)?;
    compare_error(&expected, &error)
}

fn read_options(case: &Case) -> Result<CaseOptions, String> {
    let bytes = read_companion(case, "options")?;
    let lines = structured_lines(&bytes, "options")?;
    if lines.len() != 4 {
        return Err("options companion must contain exactly four assignments".to_owned());
    }
    let expected_keys = ["input", "mode", "header", "ragged"];
    let mut values = BTreeMap::new();
    for (line, expected_key) in lines.iter().zip(expected_keys) {
        let (key, value) = line
            .split_once('=')
            .ok_or_else(|| "malformed options assignment".to_owned())?;
        if key != expected_key || values.insert(key, value).is_some() {
            return Err("options keys are missing, duplicate, or out of order".to_owned());
        }
    }
    let input = match values.get("input").copied() {
        Some("bytes") => InputKind::Bytes,
        Some("reader") => InputKind::Reader,
        Some("file") => InputKind::File,
        _ => return Err("invalid input option".to_owned()),
    };
    let mode = match values.get("mode").copied() {
        Some("csv") => Mode::Csv,
        Some("tsv") => Mode::Tsv,
        Some("auto") if input == InputKind::File => Mode::Auto,
        Some("auto") => return Err("auto mode is only valid for file input".to_owned()),
        _ => return Err("invalid mode option".to_owned()),
    };
    if input != InputKind::File && mode != case.mode_directory {
        return Err("byte and reader mode must match the fixture directory".to_owned());
    }
    if mode == Mode::Auto && extension_mode(&case.source) != Some(case.mode_directory) {
        return Err("auto mode does not match the source extension".to_owned());
    }
    let header = match values.get("header").copied() {
        Some("present") => HeaderMode::Present,
        Some("absent") => HeaderMode::Absent,
        _ => return Err("invalid header option".to_owned()),
    };
    let ragged = match values.get("ragged").copied() {
        Some("error") => RaggedPolicy::Error,
        Some("pad-empty") => RaggedPolicy::PadEmpty,
        Some("truncate") => RaggedPolicy::Truncate,
        _ => return Err("invalid ragged option".to_owned()),
    };
    Ok(CaseOptions {
        input,
        mode,
        header,
        ragged,
    })
}

fn extension_mode(path: &Path) -> Option<Mode> {
    match path.extension()?.to_str()?.to_ascii_lowercase().as_str() {
        "csv" => Some(Mode::Csv),
        "tsv" => Some(Mode::Tsv),
        _ => None,
    }
}

fn to_api_options(case: CaseOptions, limits: Limits) -> Options {
    Options {
        mode: case.mode,
        header: case.header,
        ragged: case.ragged,
        limits,
    }
}

fn run_parse(
    case: &Case,
    source: &[u8],
    options: Options,
    input: InputKind,
) -> Result<Table, TableError> {
    match input {
        InputKind::Bytes => parse(source, options),
        InputKind::Reader => parse_reader(BufReader::new(Cursor::new(source.to_vec())), options),
        InputKind::File => parse_file(&case.source, options),
    }
}

fn run_lossless(
    case: &Case,
    source: &[u8],
    options: Options,
    input: InputKind,
) -> Result<table::SourceTree, TableError> {
    match input {
        InputKind::Bytes => parse_lossless(source, options),
        InputKind::Reader => {
            parse_reader_lossless(BufReader::new(Cursor::new(source.to_vec())), options)
        }
        InputKind::File => parse_file_lossless(&case.source, options),
    }
}

fn compare_values(table: &Table, bytes: &[u8]) -> Result<(), String> {
    let lines = structured_lines(bytes, "expected.values")?;
    let mut expected = Vec::new();
    for line in lines {
        let mut parts = line.splitn(3, '\t');
        let kind = parts.next().unwrap_or_default();
        let path = parts
            .next()
            .ok_or_else(|| "missing values path".to_owned())?;
        let payload = parts
            .next()
            .ok_or_else(|| "missing values JSON payload".to_owned())?;
        if kind != "table" || path.is_empty() {
            return Err("invalid expected.values record".to_owned());
        }
        let decoded = JsonParser::new(payload).parse()?;
        expected.push((path.to_owned(), decoded));
    }
    let actual = table_values(table);
    if expected != actual {
        return Err("semantic values differ from expected.values".to_owned());
    }
    Ok(())
}

fn table_values(table: &Table) -> Vec<(String, Json)> {
    let mut result = Vec::new();
    result.push((
        "/mode".to_owned(),
        Json::String(table.mode().as_str().to_owned()),
    ));
    result.push((
        "/header_present".to_owned(),
        Json::Bool(table.header_present()),
    ));
    result.push((
        "/columns".to_owned(),
        Json::Array(
            table
                .column_names()
                .iter()
                .cloned()
                .map(Json::String)
                .collect(),
        ),
    ));
    for row in 0..table.row_count() {
        result.push((
            format!("/rows/{row}"),
            Json::Array(
                table
                    .row(row)
                    .unwrap_or_default()
                    .iter()
                    .cloned()
                    .map(Json::String)
                    .collect(),
            ),
        ));
    }
    let ragged = table.ragged_metadata();
    result.push((
        "/ragged".to_owned(),
        Json::Object(vec![
            (
                "policy".to_owned(),
                Json::String(table.ragged_policy().as_str().to_owned()),
            ),
            (
                "synthesized".to_owned(),
                Json::Array(
                    ragged
                        .synthesized
                        .iter()
                        .map(|event| {
                            Json::Object(vec![
                                ("row".to_owned(), Json::Number(event.row)),
                                ("column".to_owned(), Json::Number(event.column)),
                            ])
                        })
                        .collect(),
                ),
            ),
            (
                "discarded".to_owned(),
                Json::Array(
                    ragged
                        .discarded
                        .iter()
                        .map(|event| {
                            Json::Object(vec![
                                ("row".to_owned(), Json::Number(event.row)),
                                ("column".to_owned(), Json::Number(event.column)),
                                ("source_field".to_owned(), Json::Number(event.source_field)),
                            ])
                        })
                        .collect(),
                ),
            ),
        ]),
    ));
    result
}

fn parse_expected_error(bytes: &[u8]) -> Result<ExpectedError, String> {
    let lines = structured_lines(bytes, "expected.error")?;
    if lines.is_empty() {
        return Err("expected.error has no category".to_owned());
    }
    let allowed = [
        "category",
        "byte_offset",
        "byte_length",
        "line",
        "column",
        "record",
        "field",
        "limit",
        "expected_width",
        "actual_width",
        "first_byte_offset",
        "first_byte_length",
        "first_line",
        "first_column",
        "expected",
        "actual",
    ];
    let mut values = BTreeMap::new();
    let mut order = Vec::new();
    for (index, line) in lines.iter().enumerate() {
        let (key, value) = line
            .split_once('=')
            .ok_or_else(|| "malformed error assignment".to_owned())?;
        if !allowed.contains(&key) || values.insert(key, value).is_some() {
            return Err("unknown or duplicate expected.error key".to_owned());
        }
        order.push(key);
        if index == 0 && key != "category" {
            return Err("category must be the first error field".to_owned());
        }
    }
    let category = values
        .get("category")
        .copied()
        .ok_or_else(|| "missing error category".to_owned())?;
    let stable_categories = [
        "invalid-utf8",
        "invalid-quote",
        "unterminated-quoted-field",
        "invalid-control",
        "invalid-record",
        "invalid-header",
        "duplicate-column",
        "invalid-row-width",
        "resource-limit",
    ];
    if !stable_categories.contains(&category) {
        return Err("invalid shared source error category".to_owned());
    }
    let position_keys = ["byte_offset", "byte_length", "line", "column"];
    let present_positions = position_keys
        .iter()
        .filter(|key| values.contains_key(**key))
        .count();
    if present_positions != 0 && present_positions != position_keys.len() {
        return Err("source position fields must be complete".to_owned());
    }
    let source_position = if present_positions == position_keys.len() {
        Some(Position {
            byte_offset: number(&values, "byte_offset")?,
            byte_length: number(&values, "byte_length")?,
            line: number(&values, "line")?,
            column: number(&values, "column")?,
        })
    } else {
        None
    };
    if values.contains_key("field") && !values.contains_key("record") {
        return Err("field requires record".to_owned());
    }
    if (values.contains_key("record") || values.contains_key("field")) && source_position.is_none()
    {
        return Err("record and field require source positions".to_owned());
    }
    let first_keys = [
        "first_byte_offset",
        "first_byte_length",
        "first_line",
        "first_column",
    ];
    let first_count = first_keys
        .iter()
        .filter(|key| values.contains_key(**key))
        .count();
    if first_count != 0 && first_count != first_keys.len() {
        return Err("first-occurrence position fields must be complete".to_owned());
    }
    let first_occurrence = if first_count == first_keys.len() {
        Some(Position {
            byte_offset: number(&values, "first_byte_offset")?,
            byte_length: number(&values, "first_byte_length")?,
            line: number(&values, "first_line")?,
            column: number(&values, "first_column")?,
        })
    } else {
        None
    };
    let expected_width = optional_number(&values, "expected_width")?;
    let actual_width = optional_number(&values, "actual_width")?;
    if expected_width.is_some() != actual_width.is_some() {
        return Err("row width details must be paired".to_owned());
    }
    let expected = values.get("expected").map(|value| (*value).to_owned());
    let actual = values.get("actual").map(|value| (*value).to_owned());
    if expected.is_some() != actual.is_some() {
        return Err("expected and actual token details must be paired".to_owned());
    }
    let allowed_token = [
        "delimiter",
        "double-quote",
        "LF",
        "CRLF",
        "EOF",
        "field",
        "record",
        "valid-utf8-scalar",
        "data",
    ];
    if expected
        .as_deref()
        .is_some_and(|token| !allowed_token.contains(&token))
        || actual
            .as_deref()
            .is_some_and(|token| !allowed_token.contains(&token))
    {
        return Err("invalid expected or actual token detail".to_owned());
    }
    match category {
        "resource-limit" if !values.contains_key("limit") => {
            return Err("resource-limit requires a limit".to_owned());
        }
        "invalid-row-width"
            if expected_width.is_none()
                || source_position.is_none()
                || !values.contains_key("record") =>
        {
            return Err("row-width error lacks required details".to_owned());
        }
        "duplicate-column"
            if source_position.is_none()
                || first_occurrence.is_none()
                || !values.contains_key("field") =>
        {
            return Err("duplicate-column error lacks occurrence details".to_owned());
        }
        "invalid-header" if source_position.is_none() || !values.contains_key("field") => {
            return Err("invalid-header error lacks position details".to_owned());
        }
        _ => {}
    }
    if let Some(limit) = values.get("limit") {
        let limit_names = [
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
        ];
        if category != "resource-limit" || !limit_names.contains(limit) {
            return Err("inapplicable or unknown limit detail".to_owned());
        }
    }
    if (expected_width.is_some() || actual_width.is_some()) && category != "invalid-row-width" {
        return Err("row-width details on a non-width error".to_owned());
    }
    if first_occurrence.is_some() && category != "duplicate-column" {
        return Err("first occurrence on a non-duplicate error".to_owned());
    }
    if category == "invalid-row-width" {
        let expected_width = expected_width.ok_or_else(|| "missing expected width".to_owned())?;
        let actual_width = actual_width.ok_or_else(|| "missing actual width".to_owned())?;
        if actual_width == expected_width
            || (actual_width > expected_width) != values.contains_key("field")
        {
            return Err("row-width field index does not match the width relation".to_owned());
        }
    }
    let expected_order = canonical_error_order(&values);
    if order != expected_order {
        return Err("expected.error keys are out of order".to_owned());
    }
    Ok(ExpectedError {
        category: Some(category.to_owned()),
        position: source_position,
        record: optional_number(&values, "record")?,
        field: optional_number(&values, "field")?,
        limit: values.get("limit").map(|value| (*value).to_owned()),
        expected_width,
        actual_width,
        first_occurrence,
        expected,
        actual,
    })
}

fn canonical_error_order(values: &BTreeMap<&str, &str>) -> Vec<&'static str> {
    let sequence = [
        "category",
        "byte_offset",
        "byte_length",
        "line",
        "column",
        "record",
        "field",
        "limit",
        "expected_width",
        "actual_width",
        "first_byte_offset",
        "first_byte_length",
        "first_line",
        "first_column",
        "expected",
        "actual",
    ];
    sequence
        .into_iter()
        .filter(|key| values.contains_key(*key))
        .collect()
}

fn compare_error(expected: &ExpectedError, actual: &TableError) -> Result<(), String> {
    if expected.category.as_deref() != Some(actual.category().as_str())
        || expected.position != actual.position()
        || expected.record != actual.record()
        || expected.field != actual.field()
        || expected.limit.as_deref() != actual.limit()
        || expected.expected_width != actual.expected_width()
        || expected.actual_width != actual.actual_width()
        || expected.first_occurrence != actual.first_occurrence()
        || expected.expected.as_deref() != actual.expected()
        || expected.actual.as_deref() != actual.actual()
    {
        return Err(format!(
            "diagnostic mismatch: expected {:?}, received {} at {:?}, record {:?}, field {:?}, limit {:?}, widths {:?}/{:?}",
            expected,
            actual.category().as_str(),
            actual.position(),
            actual.record(),
            actual.field(),
            actual.limit(),
            actual.expected_width(),
            actual.actual_width()
        ));
    }
    Ok(())
}

fn parse_limit(bytes: &[u8]) -> Result<(&'static str, i64), String> {
    let lines = structured_lines(bytes, "limits")?;
    if lines.len() != 1 {
        return Err("limits companion must have exactly one assignment".to_owned());
    }
    let (name, raw_value) = lines[0]
        .split_once('=')
        .ok_or_else(|| "malformed limits assignment".to_owned())?;
    let names = [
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
    ];
    let name = names
        .iter()
        .copied()
        .find(|candidate| *candidate == name)
        .ok_or_else(|| "unknown limit name".to_owned())?;
    let value = parse_decimal(raw_value)?;
    if value == 0 {
        return Err("limit value must be positive".to_owned());
    }
    Ok((name, value))
}

fn set_limit(limits: &mut Limits, name: &str, value: i64) -> Result<(), String> {
    let field = match name {
        "max_input_bytes" => &mut limits.max_input_bytes,
        "max_records" => &mut limits.max_records,
        "max_data_rows" => &mut limits.max_data_rows,
        "max_fields_per_record" => &mut limits.max_fields_per_record,
        "max_total_fields" => &mut limits.max_total_fields,
        "max_columns" => &mut limits.max_columns,
        "max_header_bytes" => &mut limits.max_header_bytes,
        "max_cell_bytes" => &mut limits.max_cell_bytes,
        "max_total_cell_bytes" => &mut limits.max_total_cell_bytes,
        "max_retained_source_bytes" => &mut limits.max_retained_source_bytes,
        "max_syntax_metadata_units" => &mut limits.max_syntax_metadata_units,
        "max_diagnostics" => &mut limits.max_diagnostics,
        "max_diagnostic_bytes" => &mut limits.max_diagnostic_bytes,
        "max_canonical_output_bytes" => &mut limits.max_canonical_output_bytes,
        _ => return Err("unknown limit".to_owned()),
    };
    *field = value;
    Ok(())
}

fn structured_lines<'a>(bytes: &'a [u8], name: &str) -> Result<Vec<&'a str>, String> {
    if bytes.starts_with(b"\xef\xbb\xbf") || bytes.contains(&b'\r') || !bytes.ends_with(b"\n") {
        return Err(format!("{name} companion violates byte rules"));
    }
    let text = std::str::from_utf8(bytes).map_err(|_| format!("{name} companion is not UTF-8"))?;
    if text.ends_with("\n\n") {
        return Err(format!("{name} companion has more than one final LF"));
    }
    let lines = text
        .strip_suffix('\n')
        .unwrap_or_default()
        .split('\n')
        .collect::<Vec<_>>();
    if lines.iter().any(|line| line.is_empty()) {
        return Err(format!("{name} companion contains a blank line"));
    }
    Ok(lines)
}

fn read_companion(case: &Case, suffix: &str) -> Result<Vec<u8>, String> {
    let path = case
        .companions
        .get(suffix)
        .ok_or_else(|| format!("missing {suffix} companion"))?;
    fs::read(path).map_err(|error| format!("cannot read {}: {error}", path.display()))
}

fn number(values: &BTreeMap<&str, &str>, key: &str) -> Result<usize, String> {
    let value = values
        .get(key)
        .copied()
        .ok_or_else(|| format!("missing {key}"))?;
    let parsed = parse_decimal(value)?;
    usize::try_from(parsed).map_err(|_| format!("{key} is out of range"))
}

fn optional_number(values: &BTreeMap<&str, &str>, key: &str) -> Result<Option<usize>, String> {
    values.get(key).map(|_| number(values, key)).transpose()
}

fn parse_decimal(value: &str) -> Result<i64, String> {
    if value.is_empty()
        || (value.len() > 1 && value.starts_with('0'))
        || !value.bytes().all(|byte| byte.is_ascii_digit())
    {
        return Err("invalid canonical decimal integer".to_owned());
    }
    value
        .parse::<i64>()
        .map_err(|_| "decimal integer is out of range".to_owned())
}

struct JsonParser<'a> {
    source: &'a str,
    index: usize,
    depth: usize,
}

impl<'a> JsonParser<'a> {
    fn new(source: &'a str) -> Self {
        Self {
            source,
            index: 0,
            depth: 0,
        }
    }

    fn parse(mut self) -> Result<Json, String> {
        let value = self.value()?;
        if self.index != self.source.len() {
            return Err("trailing bytes in JSON payload".to_owned());
        }
        Ok(value)
    }

    fn value(&mut self) -> Result<Json, String> {
        match self.peek() {
            Some(b'"') => self.string().map(Json::String),
            Some(b't') if self.take_literal("true") => Ok(Json::Bool(true)),
            Some(b'f') if self.take_literal("false") => Ok(Json::Bool(false)),
            Some(b'[') => self.array(),
            Some(b'{') => self.object(),
            Some(byte) if byte.is_ascii_digit() => self.number().map(Json::Number),
            _ => Err("unsupported or malformed JSON value".to_owned()),
        }
    }

    fn array(&mut self) -> Result<Json, String> {
        self.enter_depth()?;
        self.index += 1;
        let mut values = Vec::new();
        if self.peek() == Some(b']') {
            self.index += 1;
            self.depth -= 1;
            return Ok(Json::Array(values));
        }
        loop {
            values.push(self.value()?);
            match self.peek() {
                Some(b',') => self.index += 1,
                Some(b']') => {
                    self.index += 1;
                    self.depth -= 1;
                    return Ok(Json::Array(values));
                }
                _ => return Err("malformed JSON array".to_owned()),
            }
        }
    }

    fn object(&mut self) -> Result<Json, String> {
        self.enter_depth()?;
        self.index += 1;
        let mut members = Vec::new();
        if self.peek() == Some(b'}') {
            self.index += 1;
            self.depth -= 1;
            return Ok(Json::Object(members));
        }
        loop {
            if self.peek() != Some(b'"') {
                return Err("JSON object key must be a string".to_owned());
            }
            let key = self.string()?;
            if members.iter().any(|(existing, _)| existing == &key) {
                return Err("duplicate JSON object key".to_owned());
            }
            if self.peek() != Some(b':') {
                return Err("missing JSON object colon".to_owned());
            }
            self.index += 1;
            let value = self.value()?;
            members.push((key, value));
            match self.peek() {
                Some(b',') => self.index += 1,
                Some(b'}') => {
                    self.index += 1;
                    self.depth -= 1;
                    return Ok(Json::Object(members));
                }
                _ => return Err("malformed JSON object".to_owned()),
            }
        }
    }

    fn string(&mut self) -> Result<String, String> {
        self.index += 1;
        let mut value = String::new();
        loop {
            let byte = self
                .peek()
                .ok_or_else(|| "unterminated JSON string".to_owned())?;
            match byte {
                b'"' => {
                    self.index += 1;
                    return Ok(value);
                }
                b'\\' => {
                    self.index += 1;
                    let escaped = self
                        .peek()
                        .ok_or_else(|| "truncated JSON escape".to_owned())?;
                    self.index += 1;
                    match escaped {
                        b'"' => value.push('"'),
                        b'\\' => value.push('\\'),
                        b'/' => value.push('/'),
                        b'b' => value.push('\u{0008}'),
                        b'f' => value.push('\u{000c}'),
                        b'n' => value.push('\n'),
                        b'r' => value.push('\r'),
                        b't' => value.push('\t'),
                        b'u' => {
                            let first = self.hex_quad()?;
                            let scalar = if (0xD800..=0xDBFF).contains(&first) {
                                if self.source.as_bytes().get(self.index..self.index + 2)
                                    != Some(b"\\u")
                                {
                                    return Err(
                                        "high surrogate lacks a low-surrogate escape".to_owned()
                                    );
                                }
                                self.index += 2;
                                let second = self.hex_quad()?;
                                if !(0xDC00..=0xDFFF).contains(&second) {
                                    return Err("invalid low-surrogate escape".to_owned());
                                }
                                0x10000 + ((first - 0xD800) << 10) + (second - 0xDC00)
                            } else if (0xDC00..=0xDFFF).contains(&first) {
                                return Err("isolated low-surrogate escape".to_owned());
                            } else {
                                first
                            };
                            value.push(
                                char::from_u32(scalar)
                                    .ok_or_else(|| "invalid JSON scalar".to_owned())?,
                            );
                        }
                        _ => return Err("invalid JSON escape".to_owned()),
                    }
                }
                0x00..=0x1F => return Err("raw control in JSON string".to_owned()),
                _ => {
                    let character = self.source[self.index..]
                        .chars()
                        .next()
                        .ok_or_else(|| "invalid UTF-8 JSON string".to_owned())?;
                    value.push(character);
                    self.index += character.len_utf8();
                }
            }
        }
    }

    fn hex_quad(&mut self) -> Result<u32, String> {
        let end = self
            .index
            .checked_add(4)
            .ok_or_else(|| "JSON offset overflow".to_owned())?;
        let digits = self
            .source
            .as_bytes()
            .get(self.index..end)
            .ok_or_else(|| "truncated Unicode escape".to_owned())?;
        let mut value = 0u32;
        for digit in digits {
            let nibble = match digit {
                b'0'..=b'9' => u32::from(*digit - b'0'),
                b'a'..=b'f' => u32::from(*digit - b'a' + 10),
                b'A'..=b'F' => u32::from(*digit - b'A' + 10),
                _ => return Err("invalid hexadecimal Unicode escape".to_owned()),
            };
            value = (value << 4) | nibble;
        }
        self.index = end;
        Ok(value)
    }

    fn number(&mut self) -> Result<usize, String> {
        let start = self.index;
        while self.peek().is_some_and(|byte| byte.is_ascii_digit()) {
            self.index += 1;
        }
        let text = &self.source[start..self.index];
        if text.len() > 1 && text.starts_with('0') {
            return Err("noncanonical JSON integer".to_owned());
        }
        text.parse::<usize>()
            .map_err(|_| "JSON integer out of range".to_owned())
    }

    fn enter_depth(&mut self) -> Result<(), String> {
        self.depth = self
            .depth
            .checked_add(1)
            .ok_or_else(|| "JSON nesting overflow".to_owned())?;
        if self.depth > 64 {
            return Err("JSON nesting limit exceeded".to_owned());
        }
        Ok(())
    }

    fn take_literal(&mut self, literal: &str) -> bool {
        if self
            .source
            .as_bytes()
            .get(self.index..self.index + literal.len())
            == Some(literal.as_bytes())
        {
            self.index += literal.len();
            true
        } else {
            false
        }
    }

    fn peek(&self) -> Option<u8> {
        self.source.as_bytes().get(self.index).copied()
    }
}

#[cfg(test)]
mod companion_tests {
    use super::{structured_lines, Json, JsonParser};

    #[test]
    fn companion_json_rejects_duplicate_decoded_keys_and_noncanonical_numbers() {
        assert!(JsonParser::new(r#"{"a":1,"\u0061":2}"#).parse().is_err());
        assert!(JsonParser::new("01").parse().is_err());
    }

    #[test]
    fn companion_json_decodes_valid_surrogate_pairs() {
        assert_eq!(
            JsonParser::new(r#""\uD83D\uDE00""#).parse(),
            Ok(Json::String("😀".to_owned()))
        );
        assert!(JsonParser::new(r#""\uD800""#).parse().is_err());
    }

    #[test]
    fn structured_companions_reject_crlf_and_blank_lines() {
        assert!(structured_lines(b"input=bytes\r\n", "options").is_err());
        assert!(structured_lines(b"input=bytes\n\n", "options").is_err());
    }
}
