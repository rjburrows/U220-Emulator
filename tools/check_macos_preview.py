"""Inspect U-220 universal Release bundles without changing the build or installations."""
import hashlib
import json
from pathlib import Path
import plistlib
import re
import subprocess
import sys
import tempfile

NAME = "U-220 Emulator"
ARCHES = {"arm64", "x86_64"}
FORMATS = {"Standalone": "app", "AU": "component", "VST3": "vst3"}
EXE = "MacOS/" + NAME
RESOURCES = {"Standalone": "Resources/RecentFilesMenuTemplate.nib",
             "VST3": "Resources/moduleinfo.json"}


def run(*args):
    return subprocess.check_output(args, text=True)


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def inventory(bundle, kind):
    expected = {"Contents/" + path for path in ("PkgInfo", "Info.plist", EXE)}
    expected.add("Contents/Resources/AppIcon.icns")
    if kind in RESOURCES:
        expected.add("Contents/" + RESOURCES[kind])
    allowed = expected | {"Contents/_CodeSignature/CodeResources"}
    dirs = {str(d) for f in allowed for d in Path(f).parents}
    require(bundle.is_dir() and not bundle.is_symlink(), f"Missing or linked {kind}")
    files = set()
    for path in bundle.rglob("*"):
        name = str(path.relative_to(bundle))
        require(not path.is_symlink(), f"Linked entry {name}")
        if path.is_dir():
            require(name in dirs, f"Unexpected directory {name}")
        else:
            require(path.is_file() and name in allowed, f"Unexpected payload {name}")
            files.add(name)
    require(expected <= files, f"Missing {expected - files}")
    return {name: hashlib.sha256((bundle / name).read_bytes()).hexdigest()
            for name in sorted(files)}


def check_metadata(contents, kind, version):
    info = plistlib.loads((contents / "Info.plist").read_bytes())
    for key, value in {"CFBundleExecutable": NAME, "CFBundleVersion": version,
                       "CFBundleShortVersionString": version,
                       "CFBundleIdentifier": "org.rolandmidi.u220emulator"}.items():
        require(info.get(key) == value, f"{kind} incorrect {key}")
    if kind == "AU":
        component, = info["AudioComponents"]
        require([component[k] for k in ("type", "subtype", "manufacturer", "name")] ==
                ["aumu", "Utwo", "Rmid", "MIDI Vintage: " + NAME], "AU identity changed")
    if kind == "VST3":
        # JUCE generates trailing commas in the module description.
        raw = (contents / RESOURCES[kind]).read_text()
        module = json.loads(re.sub(r",\s*([}\]])", r"\1", raw))
        require((module["Name"], module["Version"], module["Factory Info"]["Vendor"]) ==
                (NAME, version, "MIDI Vintage"), "VST3 identity changed")


def check_binary(binary):
    require(set(run("lipo", "-archs", binary).split()) == ARCHES, "Expected universal build")
    for arch in sorted(ARCHES):
        commands = run("otool", "-arch", arch, "-l", binary)
        require(re.findall(r"^\s*minos\s+(\S+)", commands, re.M) == ["11.0"],
                f"{arch} expected macOS 11.0 minimum")
        for line in run("otool", "-arch", arch, "-L", binary).splitlines()[1:]:
            require(line.strip().startswith(("/usr/lib/", "/System/Library/")),
                    f"{arch} external dependency {line}")


def main(build):
    cmake = Path(__file__).resolve().parents[1] / "CMakeLists.txt"
    version = re.search(r"project\(RolandU220 VERSION ([\d.]+)", cmake.read_text())[1]
    root = build / "plugin/U220Emulator_artefacts/Release"
    report = {"version": version, "architectures": sorted(ARCHES), "minimum": "11.0",
              "original_files": {}}
    with tempfile.TemporaryDirectory() as scratch:
        for kind, suffix in FORMATS.items():
            bundle = root / kind / (NAME + "." + suffix)
            report["original_files"][kind] = inventory(bundle, kind)
            check_metadata(bundle / "Contents", kind, version)
            check_binary(bundle / "Contents" / EXE)
            copy = Path(scratch) / bundle.name
            run("ditto", "--norsrc", "--noextattr", bundle, copy)
            run("codesign", "--force", "--sign", "-", copy)
            run("codesign", "--verify", "--strict", "--all-architectures", copy)
            inventory(copy, kind)
    report["temporary_copy_signatures"] = "ad hoc verified"
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: python3 tools/check_macos_preview.py BUILD_DIR")
    try:
        main(Path(sys.argv[1]).resolve())
    except (ValueError, OSError, KeyError, subprocess.CalledProcessError) as exc:
        sys.exit(f"FAIL: {exc}")
