import concurrent.futures
import unittest

import table


class LifecycleTests(unittest.TestCase):
    def test_repeated_create_close_and_parse_failure(self):
        for _ in range(100):
            value = table.Table.parse(b"x\n")
            value.close()
            value.close()
            with self.assertRaises(RuntimeError):
                value.cell(0, 0)
            with self.assertRaises(table.TableError):
                table.SourceTree.parse(b'"unterminated')
            with self.assertRaises(table.TableError):
                table.Table.parse(b"a,b\n1\n")

    def test_source_tree_use_after_close(self):
        tree = table.SourceTree.parse(b"a,b\n1,2\n")
        view = tree.table
        tree.close()
        tree.close()
        with self.assertRaises(RuntimeError):
            tree.record_span(0)
        with self.assertRaises(RuntimeError):
            view.cell(0, 0)

    def test_context_manager(self):
        with table.Table.parse(b"x\n") as parsed:
            self.assertEqual(parsed.cell(0, 0), b"x")
        with self.assertRaises(RuntimeError):
            parsed.cell(0, 0)

    def test_two_threads_parse_independently(self):
        def parse(value):
            for _ in range(50):
                parsed = table.Table.parse(value)
                result = parsed.cell(0, 0)
                parsed.close()
                if result != value.rstrip(b"\n"):
                    return False
            return True

        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
            results = list(pool.map(parse, (b"first\n", b"second\n")))
        self.assertEqual(results, [True, True])


if __name__ == "__main__":
    unittest.main()
