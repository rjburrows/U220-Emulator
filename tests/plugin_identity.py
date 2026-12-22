"""Published U-220 plug-in identities, independent of release version."""
import json
import plistlib
import re
import sys
from pathlib import Path

PRODUCT = "U-220 Emulator"
VENDOR = "MIDI Vintage"
BUNDLE = "org.rolandmidi.u220emulator"


def expect(actual, expected, field):
    if actual != expected:
        raise ValueError(f"{field}: expected {expected!r}, found {actual!r}")


def verify(module, au=None):
    info = json.loads(re.sub(r",\s*([}\]])", r"\1", module.read_text(encoding="utf-8")))
    expect(info["Name"], PRODUCT, "product")
    expect(info["Factory Info"]["Vendor"], VENDOR, "vendor")
    expect([(c["Category"], c["CID"], c["Name"], c["Vendor"]) for c in info["Classes"]], [
        ("Audio Module Class", "ABCDEF019182FAEB526D69645574776F", PRODUCT, VENDOR),
        ("Component Controller Class", "ABCDEF011234ABCD526D69645574776F", PRODUCT, VENDOR),
    ], "VST3 classes")
    if au:
        for path in (module.parent.parent / "Info.plist", au):
            plist = plistlib.loads(path.read_bytes())
            expect(plist["CFBundleIdentifier"], BUNDLE, str(path))
        expect([(c["type"], c["subtype"], c["manufacturer"], c["name"])
                for c in plist["AudioComponents"]],
               [("aumu", "Utwo", "Rmid", VENDOR + ": " + PRODUCT)], "AU identity")


if __name__ == "__main__":
    verify(*map(Path, sys.argv[1:]))
