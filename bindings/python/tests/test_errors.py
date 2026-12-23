import unittest
import tempfile
from pathlib import Path

import table
from table import _table


class ErrorTests(unittest.TestCase):
    def test_every_exported_status_and_category_has_mapping(self):
        statuses = {getattr(_table, name) for name in dir(_table)
                    if name.startswith("TABLE_ABI_STATUS_")}
        categories = {getattr(_table, name) for name in dir(_table)
                      if name.startswith("TABLE_ABI_CATEGORY_")}
        status_names = {name for name in dir(_table)
                        if name.startswith("TABLE_ABI_STATUS_")}
        category_names = {name for name in dir(_table)
                          if name.startswith("TABLE_ABI_CATEGORY_")}
        self.assertEqual(statuses, set(table.STATUS_NAMES))
        self.assertEqual(categories, set(table.CATEGORY_NAMES))
        self.assertEqual(status_names, set(table.STATUS_EXCEPTION_MAPPING))
        self.assertEqual(category_names, set(table.CATEGORY_EXCEPTION_MAPPING))
        self.assertIsNone(table.STATUS_EXCEPTION_MAPPING["TABLE_ABI_STATUS_EOF"])
        self.assertIs(table.STATUS_EXCEPTION_MAPPING["TABLE_ABI_STATUS_ERROR"],
                      table.TableError)
        self.assertTrue(all(exc is table.TableError
                            for exc in table.CATEGORY_EXCEPTION_MAPPING.values()))

    def test_error_fields_and_structured_details(self):
        with self.assertRaises(table.TableError) as caught:
            table.Table.parse(b'"a"x\n')
        error = caught.exception
        self.assertEqual(error.status, "TABLE_ABI_STATUS_ERROR")
        self.assertEqual(error.category, "TABLE_ABI_CATEGORY_INVALID_QUOTE")
        self.assertTrue(error.message)
        self.assertIsInstance(error.details["position"]["byte_offset"], int)

    def test_duplicate_column_details(self):
        with self.assertRaises(table.TableError) as caught:
            table.Table.parse(b"a,a\n", table.Options(header=True))
        self.assertEqual(caught.exception.category, "TABLE_ABI_CATEGORY_DUPLICATE_COLUMN")
        self.assertIn("first_occurrence", caught.exception.details)

    def test_file_io_error(self):
        with tempfile.TemporaryDirectory() as directory:
            missing = Path(directory) / "missing.csv"
            with self.assertRaises(table.TableError) as caught:
                table.Table.parse_file(str(missing))
        self.assertEqual(caught.exception.status, "TABLE_ABI_STATUS_IO_FAILURE")
        self.assertEqual(caught.exception.category, "TABLE_ABI_CATEGORY_IO_FAILURE")


if __name__ == "__main__":
    unittest.main()
