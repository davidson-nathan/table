#!/usr/bin/env python3
"""Fast tests for release version verification."""
import importlib.util
import io
import json
from pathlib import Path
import tarfile
import tempfile
import unittest

spec = importlib.util.spec_from_file_location("verifier", Path(__file__).with_name("check-release-artifacts.py"))
verifier = importlib.util.module_from_spec(spec)
spec.loader.exec_module(verifier)

class VersionTests(unittest.TestCase):
    def test_tags(self):
        for tag in ("v0.2.0", "v1.2.3-rc.1"):
            self.assertEqual(verifier.version_from_tag(tag), tag[1:])
        for tag in ("0.2.0", "v01.2.3", "v1.2", "v1.2.3-", "v1.2.3/other"):
            with self.assertRaises(ValueError):
                verifier.version_from_tag(tag)

    def test_python_version(self):
        self.assertEqual(verifier.python_version("1.2.3-rc.1"), "1.2.3rc1")

    def test_npm_metadata(self):
        with tempfile.TemporaryDirectory() as temp:
            directory = Path(temp)
            for kind in ("linux-x64", "linux-arm64", "macos-x64", "macos-arm64"):
                (directory / f"table-{kind}.tar.gz").write_bytes(b"fixture")
            data = json.dumps({"name": "@nathansan/table", "version": "0.2.0"}).encode()
            with tarfile.open(directory / "package.tgz", "w:gz") as archive:
                info = tarfile.TarInfo("package/package.json")
                info.size = len(data)
                archive.addfile(info, io.BytesIO(data))
            verifier.verify("table", "v0.2.0", directory)
            with self.assertRaises(ValueError):
                verifier.verify("table", "v0.3.0", directory)

if __name__ == "__main__":
    unittest.main()
