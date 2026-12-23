"""Exercise the release payload without running installer compilers."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import package_release as pkg


class Packaging(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        self.stage = self.root / "payload"
        self.exe = self.root / "Standalone/U-220 Emulator.exe"
        contents = self.root / "VST3/U-220 Emulator.vst3/Contents"
        self.vst = contents / "x86_64-win/U-220 Emulator.vst3"
        self.meta = contents / "Resources/moduleinfo.json"
        for path in (self.exe, self.vst, self.meta):
            path.parent.mkdir(parents=True)
            path.write_bytes(b"MZ" + bytes(58) + bytes([64, 0, 0, 0]) + b"PE\0\0\x64\x86")
        self.meta.write_text('{"Name":"U-220 Emulator","Version":"1.2.3",'
                             '"Factory Info":{"Vendor":"MIDI Vintage",},}')
        self.version = patch.object(pkg, "windows_version", return_value="1.2.3")
        self.version.start()
        self.addCleanup(self.version.stop)

    def stage_windows(self):
        pkg.windows_files(self.root, self.stage, "1.2.3")

    def test_allowlist_and_checksums(self):
        (self.exe.parent / "unrelated.bin").touch()
        self.stage_windows()
        manifest = self.stage / "SHA256SUMS.txt"
        pkg.checksums(self.stage, self.stage.rglob("*"), manifest)
        self.assertEqual(len(manifest.read_text().splitlines()), 3)
        archive = self.root / "test.zip"
        pkg.make_zip(self.stage, archive)
        with zipfile.ZipFile(archive) as z:
            self.assertEqual(len(z.namelist()), 4)
            self.assertEqual(z.read("payload/" + self.vst.relative_to(self.root).as_posix()), self.vst.read_bytes())

    def test_wrong_arch(self):
        self.vst.write_bytes(self.vst.read_bytes()[:-2] + b"\x4c\x01")
        with self.assertRaisesRegex(ValueError, "x64"):
            self.stage_windows()

    def test_wrong_version(self):
        with self.assertRaisesRegex(ValueError, "Version mismatch"):
            pkg.windows_files(self.root, self.stage, "2.0.0")

    def test_missing_metadata(self):
        self.meta.unlink()
        with self.assertRaisesRegex(ValueError, "Unexpected Windows"):
            self.stage_windows()

    def test_offline_dependency(self):
        tree = self.root / "dependency"
        tree.mkdir()
        source = tree / "test.h"
        source.write_bytes(b"original")
        archive = self.root / "source.tar.gz"
        with pkg.tarfile.open(archive, "w:gz") as out:
            out.add(source, "JUCE-1/test.h")
        baseline = dict(archive_sha256=pkg.digest(archive), source_files=1, version="1")
        pkg.verify_juce_archive(archive, tree, baseline)
        source.write_bytes(b"modified")
        with self.assertRaisesRegex(ValueError, "source mismatch"):
            pkg.verify_juce_archive(archive, tree, baseline)
        archive.write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "checksum mismatch"):
            pkg.verify_juce_archive(archive, tree, baseline)

    def test_portable_checksum_manifest(self):
        manifest = self.root / "SHA256SUMS.txt"
        pkg.checksums(self.root, [self.vst, self.exe], manifest)
        expected = "".join(f"{pkg.digest(p)}  {p.relative_to(self.root).as_posix()}\n"
                           for p in [self.exe, self.vst])
        self.assertEqual(manifest.read_bytes(), expected.encode("utf-8"))

    def test_packaged_document_links(self):
        self.stage.mkdir()
        pkg.documentation(self.stage, {})
        docs = self.stage / "Documentation"
        self.assertEqual((docs / "QuickStart.txt").read_bytes(), (self.stage / "README.txt").read_bytes())
        self.assertIn("(docs/standalone.md)", (docs / "Guides.md").read_text(encoding="utf-8"))
        self.assertIn("(#rom-selection)", (docs / "Installation.md").read_text(encoding="utf-8"))
        for page in [*docs.glob("*.md"), *(docs / "docs").glob("*.md")]:
            for url in pkg.re.findall(r"\]\(([^)]+)\)", page.read_text(encoding="utf-8")):
                if url.startswith("https://"):
                    continue
                path, _, fragment = url.partition("#")
                target = (page.parent / path).resolve() if path else page
                self.assertTrue(target.exists() and docs in target.parents, (page, url))
                if fragment:
                    self.assertTrue(target.is_file(), (page, url))
                    headings = pkg.re.findall(r"^#+ (.*)$", target.read_text(encoding="utf-8"), pkg.re.M)
                    anchors = {pkg.re.sub(r"[^\w -]", "", h.strip().lower()).replace(" ", "-")
                               for h in headings}
                    self.assertIn(fragment, anchors, (page, url))

    def test_release_version(self):
        pkg.check_release_version("0.0.45", ["v0.0.44", "v0.0.44-r2", "v0.0.450"])
        for tag in ("v0.0.45", "0.0.45", "v0.0.45-r2"):
            with self.assertRaisesRegex(ValueError, "already uses"):
                pkg.check_release_version("0.0.45", [tag])

    def test_installer_identity(self):
        recipe = (pkg.REPO / "packaging/windows/U220Emulator.iss").read_text()
        self.assertIn("AppId={{B95D1747-9FF2-46ED-AFC8-728B648B89A2}", recipe)
        self.assertIn("AppName=" + pkg.PRODUCT, recipe)
        setup = recipe.split("[Setup]", 1)[1].split("[Types]", 1)[0].splitlines()
        self.assertIn("AppPublisher=MIDI Vintage", setup)
        self.assertIn("AppVersion={#ReleaseVersion}", setup)
        self.assertIn(r"DefaultDirName={autopf}\U-220 Emulator", setup)
        self.assertIn(r'DestDir: "{code:Vst3Path}\U-220 Emulator.vst3"', recipe)
        self.assertNotIn("D-20", recipe)

    def test_mac_destinations(self):
        for part in ["Standalone", "AU", "VST3", "Documentation"]:
            (self.stage / part).mkdir(parents=True)
        def mock_run(*args):
            if "--analyze" in args:
                args[-1].write_bytes(pkg.plistlib.dumps([{"BundleIsRelocatable": True}]))
        with patch.object(pkg, "run", side_effect=mock_run):
            pkg.mac_installer(self.stage, self.root / "unused", "1.2.3", "universal", "11.0", self.root, None)
        tree = pkg.ET.parse(self.root / "Distribution.xml")
        self.assertEqual(tree.find("options").get("hostArchitectures"), "arm64,x86_64")
        self.assertEqual(len(tree.findall("choice")), 4)
        receipts = {ref.get("id"): ref.get("version") for ref in tree.findall("pkg-ref")}
        for part in ("Standalone", "AU", "VST3", "Documentation"):
            self.assertEqual(receipts["org.rolandmidi.u220emulator." + part.lower()], "1.2.3")
            entry, = pkg.plistlib.loads((self.root / (part + ".plist")).read_bytes())
            self.assertFalse(entry["BundleIsRelocatable"])
            self.assertEqual(entry["BundleOverwriteAction"], "upgrade")
        self.assertEqual(tree.find("choice[@id='Documentation']").get("enabled"), "false")
        self.assertTrue((self.root / "AU-root/Library/Audio/Plug-Ins/Components").is_dir())


if __name__ == "__main__":
    unittest.main()
