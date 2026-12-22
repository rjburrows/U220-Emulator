"""Synthetic negative controls for the preview-source gate. No user files."""
from pathlib import Path
import sys
import tempfile
import unittest
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from audit_source import PANEL, REVIEWED_IMAGES, check_archive, inspect


class SourceAudit(unittest.TestCase):
    def test_inputs(self):
        self.assertFalse(inspect("src/valid.cpp", b"int value = 7;"))
        for name, data in [
            ("tests/compatibility/manual.txt", b"replacement"),
            ("docs/bank.SyX", b"hidden"),
            ("src/sample.cpp", bytes(10)),
            ("docs/notes.md", b"x" * 4096),
            ("docs/passwords.md", b"ghp_" + b"x" * 36),
            ("docs/notes.md", b"/Users/" + b"example/secret"),
            (PANEL, b"another picture"),
        ]:
            with self.subTest(name=name):
                self.assertTrue(inspect(name, data))

    def test_issue_templates(self):
        folder = Path(__file__).resolve().parents[1] / ".github/ISSUE_TEMPLATE"
        for name in ("bug_report.md", "feature_request.md"):
            data = (folder / name).read_bytes()
            path = ".github/ISSUE_TEMPLATE/" + name
            self.assertFalse(inspect(path, data))
            self.assertTrue(inspect(path, data + b"\0"))
            self.assertIn(b"SECURITY.md", data)
        self.assertTrue(inspect(".github/ISSUE_TEMPLATE/other.md", b"unexpected"))

    def test_reviewed_images(self):
        for name in REVIEWED_IMAGES:
            data = (Path(__file__).resolve().parents[1] / name).read_bytes()
            self.assertFalse(inspect(name, data))
            self.assertTrue(inspect(name, data + b"changed"))
        self.assertTrue(inspect("docs/images/other.png", data))

    def test_unexpected_archive_entries(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "check.zip"
            for name in ["docs/media.bin", "../README.md", "README.md"]:
                with ZipFile(path, "w") as archive:
                    archive.writestr(name, b"unexpected")
                with self.assertRaises(ValueError):
                    check_archive(path)


if __name__ == "__main__":
    unittest.main()
