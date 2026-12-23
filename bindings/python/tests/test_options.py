import unittest

import table


class OptionTests(unittest.TestCase):
    def test_modes_ragged_policy_and_limits(self):
        parsed = table.Table.parse(
            b"a\tb\nx\n",
            table.Options(mode="tsv", header=True, ragged="pad-empty"),
        )
        self.assertEqual(parsed.cell(0, 1), b"")
        parsed.close()

        with self.assertRaises(table.TableError) as caught:
            table.Table.parse(
                b"a,b\n",
                table.Options(limits=table.Limits(max_input_bytes=2)),
            )
        self.assertEqual(caught.exception.category, "TABLE_ABI_CATEGORY_RESOURCE_LIMIT")
        self.assertEqual(caught.exception.details["limit"], "max_input_bytes")

    def test_zero_limits_preserve_defaults(self):
        parsed = table.Table.parse(b"a\n", {"limits": {"max_records": 0}})
        self.assertEqual(parsed.cell(0, 0), b"a")
        parsed.close()


if __name__ == "__main__":
    unittest.main()
