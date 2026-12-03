use std::fs;
use std::path::{Path, PathBuf};

use table::{Limits, Mode, Options, RaggedPolicy};

pub struct Seed {
    pub path: PathBuf,
    pub mode: Mode,
    pub bytes: Vec<u8>,
    pub stem: String,
}

pub fn load_seeds(root_name: &str) -> Vec<Seed> {
    let root = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../tests/fixtures/fuzz")
        .join(root_name);
    let entries = fs::read_dir(&root).unwrap_or_else(|error| {
        panic!(
            "cannot read committed fuzz root {}: {error}",
            root.display()
        )
    });
    let mut paths = Vec::new();
    for entry in entries {
        let entry = entry.unwrap_or_else(|error| panic!("cannot inspect fuzz seed: {error}"));
        assert!(
            entry.file_type().expect("inspect seed type").is_file(),
            "fuzz roots contain only direct seed files"
        );
        let path = entry.path();
        let extension = path
            .extension()
            .and_then(|extension| extension.to_str())
            .expect("seed extension");
        assert!(
            extension == "csv" || extension == "tsv",
            "unexpected seed extension"
        );
        paths.push(path);
    }
    paths.sort_by(|left, right| {
        left.file_name()
            .and_then(|name| name.to_str())
            .unwrap_or_default()
            .as_bytes()
            .cmp(
                right
                    .file_name()
                    .and_then(|name| name.to_str())
                    .unwrap_or_default()
                    .as_bytes(),
            )
    });
    assert!(
        !paths.is_empty(),
        "committed fuzz root {root_name} has no seeds"
    );
    paths
        .into_iter()
        .map(|path| {
            let extension = path
                .extension()
                .and_then(|value| value.to_str())
                .unwrap_or_default();
            let mode = if extension == "tsv" {
                Mode::Tsv
            } else {
                Mode::Csv
            };
            let stem = path
                .file_stem()
                .and_then(|value| value.to_str())
                .expect("seed stem")
                .to_owned();
            let bytes = fs::read(&path)
                .unwrap_or_else(|error| panic!("cannot read seed {}: {error}", path.display()));
            Seed {
                path,
                mode,
                bytes,
                stem,
            }
        })
        .collect()
}

pub fn bounded_limits() -> Limits {
    Limits {
        max_input_bytes: 2_097_152,
        max_records: 32_768,
        max_data_rows: 32_768,
        max_fields_per_record: 8_192,
        max_total_fields: 262_144,
        max_columns: 8_192,
        max_header_bytes: 1_048_576,
        max_cell_bytes: 524_288,
        max_total_cell_bytes: 2_097_152,
        max_retained_source_bytes: 2_097_152,
        max_syntax_metadata_units: 524_288,
        max_diagnostics: 1,
        max_diagnostic_bytes: 65_536,
        max_canonical_output_bytes: 2_097_152,
    }
}

pub fn options(mode: Mode, header_present: bool, ragged: RaggedPolicy) -> Options {
    Options {
        mode,
        header: if header_present {
            table::HeaderMode::Present
        } else {
            table::HeaderMode::Absent
        },
        ragged,
        limits: bounded_limits(),
    }
}
