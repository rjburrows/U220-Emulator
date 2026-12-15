"""Verify locally built U-220 macOS outputs without installing them."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile

import audit_source
from check_macos_preview import NAME, EXE, FORMATS, inventory, check_binary, check_metadata, require

LOCATIONS = {
    "Standalone": "Applications",
    "AU": "Library/Audio/Plug-Ins/Components",
    "VST3": "Library/Audio/Plug-Ins/VST3",
    "Documentation": "Library/Application Support/U220Emulator",
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read_manifest(data):
    lines = data.decode("utf-8").splitlines()
    records = {name: value for value, name in (line.split("  ", 1) for line in lines)}
    require(len(records) == len(lines), "Duplicate checksum entry")
    return records


def verify(folder):
    pkg, = folder.glob("U220Emulator-*-macOS-universal.pkg")
    manual = pkg.with_suffix(".zip")
    manifest = folder / (pkg.stem + "-SHA256SUMS.txt")
    require(read_manifest(manifest.read_bytes()) == {p.name: sha(p.read_bytes()) for p in (pkg, manual)},
            "Release checksums differ")
    with zipfile.ZipFile(manual) as archive:
        entries = archive.infolist()
        require(all(i.filename.startswith(pkg.stem + "/") and (i.external_attr >> 16) & 0o170000 == 0o100000
                    for i in entries), "Unexpected manual ZIP entry")
        expected = {i.filename.split("/", 1)[1]: sha(archive.read(i)) for i in entries}
        require(len(entries) == len(expected), "Duplicate manual ZIP entry")
        expected.pop("SHA256SUMS.txt")
        require(expected == read_manifest(archive.read(pkg.stem + "/SHA256SUMS.txt")), "Internal checksums differ")
        require(expected.pop("README.txt") == expected["Documentation/QuickStart.txt"], "Instructions differ")
    with tempfile.TemporaryDirectory() as tmp:
        expanded = Path(tmp) / "expanded"
        subprocess.run(["pkgutil", "--expand-full", pkg, expanded], check=True)
        distribution = ET.parse(expanded / "Distribution")
        require(distribution.find("options").get("hostArchitectures") == "arm64,x86_64", "Wrong architectures")
        require(distribution.find(".//os-version").get("min") == "11.0", "Wrong minimum macOS")
        require({c.get("id") for c in distribution.findall("choice")} == set(LOCATIONS), "Wrong components")
        require(distribution.find("choice[@id='Documentation']").get("enabled") == "false", "Optional notices")
        require({p.stem for p in expanded.glob("*.pkg")} == set(LOCATIONS), "Unexpected component")
        version = pkg.stem.split("-")[1]
        actual = {}
        for part, destination in LOCATIONS.items():
            component = expanded / (part + ".pkg")
            payload = component / "Payload"
            target = payload / destination
            info = ET.parse(component / "PackageInfo").getroot()
            require(info.get("install-location") == "/" and info.get("version") == version, "Incorrect package info")
            require(not (component / "Scripts").exists(), "Unexpected installation script")
            for path in payload.rglob("*"):
                require(not path.is_symlink(), "Unexpected link in payload")
                if path.is_file():
                    actual[part + "/" + path.relative_to(target).as_posix()] = sha(path.read_bytes())
            if part == "Documentation":
                report = json.loads((target / "Build-info.json").read_text())
                require(report["source"] == audit_source.git("rev-parse", "HEAD").decode().strip(), "Wrong commit")
                audit_source.check_archive(target / "U220-Emulator-source.zip")
            else:
                bundle = target / (NAME + "." + FORMATS[part])
                inventory(bundle, part)
                check_metadata(bundle / "Contents", part, version)
                check_binary(bundle / "Contents" / EXE)
                subprocess.run(["codesign", "--verify", "--strict", "--all-architectures", bundle], check=True)
        require(actual == expected, "Installer and manual ZIP contents differ")
        print(f"PASS: {len(actual)} payload files, 4 components, 3 universal signatures and release checksums")


if __name__ == "__main__":
    verify(Path(sys.argv[1]).resolve())
