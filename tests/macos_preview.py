"""Offline negative controls for the macOS bundle preflight."""
from pathlib import Path
import plistlib
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_macos_preview as preview


class PreviewChecks(unittest.TestCase):
    def test_inventory(self):
        with tempfile.TemporaryDirectory() as base:
            bundle = Path(base)
            contents = bundle / "Contents"
            (contents / "MacOS").mkdir(parents=True)
            for name in ("Info.plist", "PkgInfo", preview.EXE):
                (contents / name).touch()
            with self.assertRaises(ValueError):
                preview.inventory(bundle, "AU")
            (contents / "Resources").mkdir()
            (contents / "Resources/AppIcon.icns").touch()
            self.assertEqual(len(preview.inventory(bundle, "AU")), 4)
            with self.assertRaises(ValueError):
                preview.inventory(bundle, "VST3")
            extra = contents / "extra.dat"
            extra.touch()
            with self.assertRaises(ValueError):
                preview.inventory(bundle, "AU")
            extra.unlink()
            extra.symlink_to(contents / "PkgInfo")
            with self.assertRaises(ValueError):
                preview.inventory(bundle, "AU")

    def test_wrong_au(self):
        with tempfile.TemporaryDirectory() as base:
            info = dict(CFBundleExecutable=preview.NAME, CFBundleVersion="1.0",
                        CFBundleShortVersionString="1.0",
                        CFBundleIdentifier="org.rolandmidi.u220emulator",
                        AudioComponents=[dict(type="aumu", subtype="Other",
                                              manufacturer="Rmid", name="MIDI Vintage: " + preview.NAME)])
            (Path(base) / "Info.plist").write_bytes(plistlib.dumps(info))
            with self.assertRaisesRegex(ValueError, "AU identity"):
                preview.check_metadata(Path(base), "AU", "1.0")

    @patch.object(preview, "run")
    def test_slice_checks(self, run):
        run.return_value = "arm64"
        with self.assertRaisesRegex(ValueError, "universal"):
            preview.check_binary("app")
        run.side_effect = ["arm64 x86_64", " minos 11.0", "app:\n /usr/lib/libSystem.B.dylib",
                           " minos 27.3"]
        with self.assertRaisesRegex(ValueError, "x86_64"):
            preview.check_binary("app")
        run.side_effect = ["arm64 x86_64", " minos 11.0", "app:\n /opt/vendor/lib.dylib"]
        with self.assertRaisesRegex(ValueError, "external"):
            preview.check_binary("app")


if __name__ == "__main__":
    unittest.main()
