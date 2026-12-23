import tempfile
import unittest
from pathlib import Path

import table


class TableTests(unittest.TestCase):
    def test_parse_accessors_and_encoding(self):
        parsed = table.Table.parse(b"name,value\nalpha,42\n", table.Options(header=True))
        self.assertEqual(parsed.row_count, 1)
        self.assertEqual(parsed.column_count, 2)
        self.assertEqual(parsed.column(0), b"name")
        self.assertEqual(parsed.column_text(1), "value")
        self.assertEqual(parsed.column_index_text("value"), 1)
        self.assertIsNone(parsed.column_index_text("missing"))
        self.assertEqual(parsed.cell(0, 0), b"alpha")
        self.assertEqual(parsed.cell_text(0, 1), "42")
        self.assertEqual(parsed.canonical_bytes(), b"name,value\nalpha,42\n")
        self.assertEqual(parsed.marshal(table.Options(mode="csv")), parsed.canonical_bytes())
        parsed.close()

    def test_parse_file_and_tsv(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "sample.tsv"
            path.write_bytes(b"left\tright\nx\ty\n")
            parsed = table.Table.parse_file(str(path), table.Options(mode="tsv"))
            self.assertEqual(parsed.cell(1, 1), b"y")
            self.assertEqual(parsed.canonical_bytes(), b"left\tright\nx\ty\n")
            parsed.close()

    def test_explicit_text_decode_is_strict(self):
        with self.assertRaises(UnicodeDecodeError):
            table.Table.decode_text(b"\xff")

    def test_sourcetree_identity_table_and_spans(self):
        source = b"name,value\r\nalpha,42"
        tree = table.SourceTree.parse(source, table.Options(header=True))
        self.assertEqual(tree.identity_bytes(), source)
        self.assertEqual(tree.source_length, len(source))
        self.assertFalse(tree.has_bom)
        self.assertEqual(tree.record_span(0), (0, 12))
        self.assertEqual(tree.field_span(1, 1), (18, 2))
        self.assertEqual(tree.cell_span(0, 0), (12, 5))
        self.assertEqual(tree.table.cell(0, 1), b"42")
        tree.close()
        with self.assertRaises(RuntimeError):
            tree.identity_bytes()

    def test_sourcetree_file(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "source.csv"
            path.write_bytes(b"a,b\n1,2\n")
            tree = table.SourceTree.parse_file(str(path))
            self.assertEqual(tree.identity_bytes(), b"a,b\n1,2\n")
            tree.close()


if __name__ == "__main__":
    unittest.main()
