use std::io::Write;
use std::process::ExitCode;

use table::{default_limits, parse_file, HeaderMode, Mode, Options, RaggedPolicy};

fn print_value(label: &str, value: &str) {
    if value.is_empty() {
        println!("{label}: <empty>");
    } else {
        println!("{label}: {value}");
    }
}

fn print_canonical(bytes: &[u8]) {
    let stdout = std::io::stdout();
    let mut output = stdout.lock();
    output.write_all(b"canonical: \"").unwrap();
    for &byte in bytes {
        match byte {
            b'\\' => output.write_all(b"\\\\").unwrap(),
            b'"' => output.write_all(b"\\\"").unwrap(),
            b'\n' => output.write_all(b"\\n").unwrap(),
            b'\r' => output.write_all(b"\\r").unwrap(),
            b'\t' => output.write_all(b"\\t").unwrap(),
            _ => output.write_all(&[byte]).unwrap(),
        }
    }
    output.write_all(b"\"\n").unwrap();
}

fn main() -> ExitCode {
    let options = Options {
        mode: Mode::Csv,
        header: HeaderMode::Present,
        ragged: RaggedPolicy::Error,
        ..Options::defaults()
    };

    let table = match parse_file("docs/examples/input.csv", options) {
        Ok(table) => table,
        Err(error) => {
            eprintln!("parse failed: {}", error.category().as_str());
            return ExitCode::FAILURE;
        }
    };

    println!("header_count: {}", table.column_count());
    for (column, name) in table.column_names().iter().enumerate() {
        print_value(&format!("column[{column}]"), name);
    }

    for row in 0..table.row_count() {
        for column in 0..table.column_count() {
            let cell = table.cell(row, column).unwrap_or("");
            print_value(&format!("cell[{row}][{column}]"), cell);
        }
    }

    match table.canonical_bytes(default_limits()) {
        Ok(bytes) => print_canonical(&bytes),
        Err(error) => {
            eprintln!("encode failed: {}", error.category().as_str());
            return ExitCode::FAILURE;
        }
    }

    ExitCode::SUCCESS
}
