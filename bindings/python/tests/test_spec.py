import json
import unittest
from pathlib import Path

import table


FIXTURE_ROOT = Path(__file__).resolve().parents[3] / "tests" / "fixtures" / "spec"
MODES = ("csv", "tsv")
CATEGORIES = ("valid", "invalid", "canonical", "limits")
COMPANION_SUFFIXES = (
    ".expected.values",
    ".expected.error",
    ".expected.output",
    ".options",
    ".limits",
)
LIMIT_NAMES = {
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


def _names(path):
    return sorted((entry.name for entry in path.iterdir()), key=lambda name: name.encode())


def _read_options(path, source_mode):
    lines = path.read_text(encoding="utf-8").splitlines()
    keys = ("input", "mode", "header", "ragged")
    if len(lines) != len(keys):
        raise AssertionError(f"{path}: expected four option lines")
    options = {}
    for key, line in zip(keys, lines):
        name, separator, value = line.partition("=")
        if not separator or name != key:
            raise AssertionError(f"{path}: malformed option {line!r}")
        options[key] = value
    if options["input"] not in {"bytes", "reader", "file"}:
        raise AssertionError(f"{path}: unknown input mode {options['input']!r}")
    if options["mode"] not in {"csv", "tsv", "auto"}:
        raise AssertionError(f"{path}: unknown table mode {options['mode']!r}")
    if options["header"] not in {"present", "absent"}:
        raise AssertionError(f"{path}: unknown header option {options['header']!r}")
    if options["ragged"] not in {"error", "pad-empty", "truncate"}:
        raise AssertionError(f"{path}: unknown ragged option {options['ragged']!r}")

    if options["mode"] == "auto":
        options["mode"] = source_mode
    elif options["input"] != "file" and options["mode"] != source_mode:
        raise AssertionError(f"{path}: concrete mode does not match source directory")
    options["header"] = options["header"] == "present"
    return options


def _read_key_values(path):
    values = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        key, separator, value = line.partition("=")
        if not separator or key in values:
            raise AssertionError(f"{path}: malformed or duplicate key {key!r}")
        values[key] = value
    return values


def _read_values(path):
    values = {}
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines():
        parts = line.split("\t", 2)
        if len(parts) != 3 or parts[0] != "table" or parts[1] in values:
            raise AssertionError(f"{path}: malformed or duplicate values record")
        key, payload = parts[1], json.loads(parts[2])
        if key.startswith("/rows/"):
            index = int(key.removeprefix("/rows/"))
            if index != len(rows):
                raise AssertionError(f"{path}: rows are not in index order")
            rows.append(payload)
        else:
            values[key] = payload
    values["/rows"] = rows
    return values


def _read_limits(path):
    values = _read_key_values(path)
    if len(values) != 1:
        raise AssertionError(f"{path}: expected one limit override")
    name, raw_value = next(iter(values.items()))
    if name not in LIMIT_NAMES:
        raise AssertionError(f"{path}: unknown limit {name!r}")
    value = int(raw_value)
    if value <= 0:
        raise AssertionError(f"{path}: limit override must be positive")
    return name, value


def _discover_cases(root):
    if _names(root) != list(MODES):
        raise AssertionError(f"{root}: expected exactly {MODES}")

    cases = []
    for mode in MODES:
        mode_dir = root / mode
        expected_categories = sorted(CATEGORIES, key=lambda name: name.encode())
        if not mode_dir.is_dir() or _names(mode_dir) != expected_categories:
            raise AssertionError(f"{mode_dir}: expected exactly {tuple(expected_categories)}")
        for category in expected_categories:
            category_dir = mode_dir / category
            if not category_dir.is_dir():
                raise AssertionError(f"{category_dir}: expected a category directory")
            cases_by_stem = {}
            for entry in category_dir.iterdir():
                if not entry.is_file():
                    raise AssertionError(f"{entry}: fixture entries must be regular files")
                name = entry.name
                suffix = next(
                    (item for item in COMPANION_SUFFIXES if name.endswith(item)), None
                )
                if suffix is not None:
                    stem = name[: -len(suffix)]
                    if not stem or suffix in cases_by_stem.setdefault(stem, {}):
                        raise AssertionError(f"{entry}: duplicate or empty fixture companion")
                    cases_by_stem[stem][suffix] = entry
                    continue
                extension = ".csv" if mode == "csv" else ".tsv"
                if name.endswith((".csv", ".tsv")):
                    if not name.endswith(extension):
                        raise AssertionError(f"{entry}: source extension does not match {mode}")
                    stem = name[: -len(extension)]
                    if not stem or "source" in cases_by_stem.setdefault(stem, {}):
                        raise AssertionError(f"{entry}: duplicate or empty fixture source")
                    cases_by_stem[stem]["source"] = entry
                    continue
                raise AssertionError(f"{entry}: unknown fixture suffix")

            required = {
                "valid": {"source", ".options", ".expected.values", ".expected.output"},
                "canonical": {"source", ".options", ".expected.values", ".expected.output"},
                "invalid": {"source", ".options", ".expected.error"},
                "limits": {"source", ".options", ".limits", ".expected.error"},
            }[category]
            for stem, companions in cases_by_stem.items():
                if set(companions) != required:
                    raise AssertionError(
                        f"{category_dir / stem}: companion mismatch, "
                        f"expected {sorted(required)}, found {sorted(companions)}"
                    )
                source_rel = companions["source"].relative_to(root).as_posix()
                cases.append((source_rel.encode(), mode, category, stem, companions))
    cases.sort(key=lambda case: case[0])
    return cases


class SpecificationTests(unittest.TestCase):
    def _assert_table_matches(self, parsed, expected, mode):
        self.assertEqual(expected["/mode"], mode)
        columns = expected["/columns"]
        rows = expected["/rows"]
        header_present = expected["/header_present"]
        row_width = max((len(row) for row in rows), default=0)
        expected_width = max(row_width, len(columns) if header_present else 0)
        self.assertEqual(parsed.column_count, expected_width)
        self.assertEqual(parsed.row_count, len(rows))
        if header_present:
            for column, name in enumerate(columns):
                self.assertEqual(parsed.column(column), name.encode("utf-8"))
        for row_index, row in enumerate(rows):
            for column_index, value in enumerate(row):
                self.assertEqual(
                    parsed.cell(row_index, column_index),
                    None if value is None else value.encode("utf-8"),
                )

    def _assert_error_matches(self, error, expected, expected_category):
        self.assertEqual(error.category, "TABLE_ABI_CATEGORY_" + expected_category.upper().replace("-", "_"))
        details = error.details
        field_mapping = {
            "byte_offset": ("position", "byte_offset"),
            "byte_length": ("position", "byte_length"),
            "line": ("position", "line"),
            "column": ("position", "column"),
            "first_byte_offset": ("first_occurrence", "byte_offset"),
            "first_byte_length": ("first_occurrence", "byte_length"),
            "first_line": ("first_occurrence", "line"),
            "first_column": ("first_occurrence", "column"),
        }
        for key, value in expected.items():
            if key == "category":
                continue
            if key in field_mapping:
                parent, child = field_mapping[key]
                self.assertIn(parent, details)
                self.assertEqual(details[parent][child], int(value), key)
            elif key in {"record", "field", "expected_width", "actual_width"}:
                self.assertEqual(details[key], int(value), key)
            elif key == "limit":
                self.assertEqual(details[key], value)
            elif key in {"expected", "actual"}:
                self.assertEqual(details[key], value)
            else:
                self.fail(f"unsupported structured error field: {key}")

    def _run_case(self, mode, category, stem, files):
        source = files["source"].read_bytes()
        options = _read_options(files[".options"], mode)
        option_values = {
            "mode": options["mode"],
            "header": options["header"],
            "ragged": options["ragged"],
        }
        changed_limit = None
        if ".limits" in files:
            changed_limit, value = _read_limits(files[".limits"])
            option_values["limits"] = {changed_limit: value}

        if category in {"valid", "canonical"}:
            expected = _read_values(files[".expected.values"])
            parsed = table.Table.parse(source, option_values)
            try:
                self._assert_table_matches(parsed, expected, options["mode"])
                canonical = parsed.canonical_bytes()
                expected_output = files[".expected.output"].read_bytes()
                self.assertEqual(canonical, expected_output)
            finally:
                parsed.close()

            reparsed = table.Table.parse(expected_output, option_values)
            try:
                self._assert_table_matches(reparsed, expected, options["mode"])
                self.assertEqual(reparsed.canonical_bytes(), expected_output)
            finally:
                reparsed.close()
            return

        expected_error = _read_key_values(files[".expected.error"])
        if category == "limits" and changed_limit == "max_canonical_output_bytes":
            parsed = table.Table.parse(source, option_values)
            try:
                with self.assertRaises(table.TableError) as caught:
                    parsed.canonical_bytes({"max_canonical_output_bytes": value})
            finally:
                parsed.close()
        elif category == "limits" and changed_limit in {
            "max_retained_source_bytes",
            "max_syntax_metadata_units",
        }:
            lossless = None
            try:
                with self.assertRaises(table.TableError) as caught:
                    if options["input"] == "file":
                        lossless = table.SourceTree.parse_file(
                            str(files["source"]), option_values
                        )
                    else:
                        lossless = table.SourceTree.parse(source, option_values)
            finally:
                if lossless is not None:
                    lossless.close()
        else:
            with self.assertRaises(table.TableError) as caught:
                table.Table.parse(source, option_values)
        error = caught.exception
        self._assert_error_matches(error, expected_error, expected_error["category"])
        if category == "limits":
            self.assertEqual(
                expected_error["category"],
                "resource-limit",
            )
            self.assertEqual(
                expected_error.get("limit"),
                changed_limit,
            )
            self.assertEqual(
                error.category,
                "TABLE_ABI_CATEGORY_RESOURCE_LIMIT",
            )
            self.assertEqual(error.details.get("limit"), expected_error.get("limit"))

    def test_specification_fixtures(self):
        cases = _discover_cases(FIXTURE_ROOT)
        executed = []
        for relative, mode, category, stem, files in cases:
            with self.subTest(case=relative.decode("utf-8")):
                self._run_case(mode, category, stem, files)
            executed.append(relative)
        self.assertEqual(len(executed), len(cases))
        self.assertEqual(len(set(executed)), len(cases))


if __name__ == "__main__":
    unittest.main()
