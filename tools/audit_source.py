#!/usr/bin/env python3
"""Check tracked preview source and every locally reachable commit, offline."""
from hashlib import sha256
import json
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys
import argparse
import zipfile

ROOT = Path(__file__).resolve().parents[1]
PANEL = "docs/images/u220-panel.png"
PANEL_HASH = "cd318a9308a1f1b5a1305eef3805ec217628d6216ff836b79f8393f5574df2d2"
TOP = {".github/ISSUE_TEMPLATE/bug_report.md", ".github/ISSUE_TEMPLATE/feature_request.md",
       ".github/workflows/package.yml", "packaging/windows/U220Emulator.iss", "packaging/README.txt", "plugin/DockIcon.mm",
       ".clang-format", ".gitattributes", ".gitignore", "CMakeLists.txt", "LICENSE",
       "README.txt", "README.md", "THIRD_PARTY.md", "SECURITY.md", "CONTRIBUTING.md"}
ALLOWED = {
    "cmake": {".cmake"}, "docs": {".md", ".txt"}, "notices": {".txt", ".json"},
    "references": {".json", ".cpp", ".h"}, "plugin": {".cpp", ".h", ".txt"},
    "src": {".cpp", ".h"}, "tests": {".cpp", ".h", ".mm", ".py"},
    "third_party": {".cpp", ".h", ".hxx", ".md", ".txt"}, "tools": {".cpp", ".py"},
}
PATTERNS = {
    "key or token": rb"-----BEGIN (?:[A-Z0-9 ]+ )?PRIVATE KEY-----|gh[pousr]_[a-zA-Z0-9]{30,}|github_pat_[a-zA-Z0-9_]{40,}|AKIA[A-Z0-9]{16}",
    "home path": rb"(?:/Users/|/home/)[a-zA-Z0-9._-]+/",
    "large encoded payload": rb"[A-Za-z0-9+/]{2048}|(?:0x[0-9a-fA-F]{2}\s*,\s*){512}",
    "private state": rb'<U220Prototype\b[^>]*\bram="[^"]{256}',
}


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT)


REVIEWED_IMAGES = {
    "docs/images/u220-recovery.png": {"1d8f2d48acf4b2d9067fe765f32d3a0447280ed4d7baa2649033ed704865c297"},
    "plugin/AppIcon.png": {"71fe30c52bdaa2a7554f5044282966a9ae5612b371e9edb9e6ee9ddc9101a145"},
    PANEL: {
        PANEL_HASH,  # Original blank display in earlier commits.
        "b3599bc72efce86e5ef74dddb4c04c974672a65c33c31b62dc08171f8de40322",
    },
    "docs/images/u220-config.png": {
        "9d5d90bb62a7d9152ec62123c37fddf4957d1aa5334f288f259d1ad08d13780b",
        "27c4b0baceac2dfe67f85ca500c1f531e1c8d6774814852106d25e198a3c1edd",
    },
    "docs/images/u220-tools.png": {
        "84e9f29e5e4844185db2db3439e60c9f6e1ce387d27075d5c281b10fcda91d39",
        "869699466e8a484371e4a6a933e762e82a2217769ce21c147bac735ac668d02e",
    },
    "docs/images/u220-sysex.png": {"36c34d6f6ca7e8de2d427e16c25d63f48a494113ed2c07e5323ca446d9d9639d"},
}


TOP.add("tests/compatibility/README.md")
REVIEWED_FIXTURES = {
    "tests/compatibility/bank100.txt": "790ed982f282afae52e11479966120d3e5bcf46f6ae4c1582fd16674f8df0705",
    "tests/compatibility/bank101.txt": "c67955358e931a98e179d4e8e35d9b2723a34e62ee2cdd090e9a392df36f6519",
    "tests/compatibility/bank102.txt": "c9a5822ecb32c7e4c70db9411117f36ce3889510f7fbdfcec1b8a7e2644d4fb4",
    "tests/compatibility/default.txt": "9ba6244a42ec14ddcf41f9a2c019a6675b5c8dfeca0894bc076cb34054b3b9c7",
    "tests/compatibility/empty.txt": "4373935a213045965d33e2d449af827863148633766e7ef1b43de48f4ce23e6d",
    "tests/compatibility/filter.txt": "18facb53d54118a09eb69bac4d177eebe0d7df40c1e69e5c806aac6127d4a6ef",
    "tests/compatibility/mac.txt": "8f91183e3591705c4e01835b01a6e08af1120a9d78297ea590be61fbf3b3df7d",
    "tests/compatibility/manual.txt": "82f0aabfa72dfe81c0bfa95c6ff023ad447d684cbc0a5735ac544a1a8030934a",
    "tests/compatibility/win.txt": "7eeba5e93fa4c11d31f8219b9fe9dfddcd5055cb07c1d0bb4d1f88ee5723d05c",
}


def inspect(name, data):
    if name in REVIEWED_FIXTURES:
        return [] if sha256(data).hexdigest() == REVIEWED_FIXTURES[name] else ["Changed state fixture"]
    if name in REVIEWED_IMAGES:
        return [] if sha256(data).hexdigest() in REVIEWED_IMAGES[name] else ["unreviewed image"]
    p = PurePosixPath(name)
    if name not in TOP and p.suffix not in ALLOWED.get(p.parts[0], set()):
        return ["unexpected source path"]
    if len(data) > 1024 * 1024 or b"\0" in data:
        return ["binary or oversized content"]
    try:
        data.decode("utf-8")
    except UnicodeDecodeError:
        return ["non-UTF8 text"]
    if name == "third_party/mcs96/mcs96_cpu.h":
        # Original MAME import provenance, retained verbatim and hash checked.
        data = data.replace(b"C:/Users/" + b"bd260/Projects/MU128-VST/mame-master", b"")
    return [label for label, pattern in PATTERNS.items() if re.search(pattern, data)]


def check_archive(path):
    """Compare an unprefixed Git source ZIP with HEAD, without extraction."""
    expected = {}
    directories = set()
    for row in git("ls-tree", "-rz", "HEAD").split(b"\0"):
        if not row:
            continue
        fields, raw = row.split(b"\t", 1)
        name = raw.decode()
        expected[name] = fields.split()[-1].decode()
        directories.update(str(p) + "/" for p in PurePosixPath(name).parents if str(p) != ".")
    seen = set()
    with zipfile.ZipFile(path) as archive:
        for entry in archive.infolist():
            name = entry.filename
            if name in seen or ((entry.external_attr >> 16) & 0o170000) == 0o120000:
                raise ValueError("Duplicate or symlink in source ZIP")
            seen.add(name)
            if entry.is_dir() and name in directories and not entry.file_size:
                continue
            if name not in expected or entry.file_size > 1024 * 1024:
                raise ValueError("Unexpected or oversized ZIP entry: " + name)
            if archive.read(entry) != git("cat-file", "blob", expected.pop(name)):
                raise ValueError("Archive content differs from HEAD: " + name)
    if expected:
        raise ValueError("Source ZIP lacks tracked files")
    print("PASS: source ZIP matches HEAD")


def audit():
    problems = []
    seen = set()
    commits = git("rev-list", "--all", "HEAD").decode().splitlines()
    if git("rev-parse", "--is-shallow-repository").strip() == b"true":
        problems.append("Complete repository history required")
    for commit in commits:
        for record in git("ls-tree", "-rz", commit).split(b"\0"):
            if not record:
                continue
            fields, raw = record.split(b"\t", 1)
            mode, kind, oid = fields.decode().split()
            name = raw.decode()
            if kind != "blob" or mode not in ("100644", "100755"):
                problems.append(f"{name}: unexpected Git mode")
            elif (name, oid) not in seen:
                seen.add((name, oid))
                for reason in inspect(name, git("cat-file", "blob", oid)):
                    problems.append(f"{commit[:9]} {name}: {reason}")

    for raw in git("ls-files", "-z", "--cached", "--others", "--exclude-standard").split(b"\0"):
        if not raw:
            continue
        name = raw.decode()
        path = ROOT / name
        if path.is_symlink() or not path.is_file():
            problems.append(f"{name}: missing or nonregular")
            continue
        for reason in inspect(name, path.read_bytes()):
            problems.append(f"{name}: {reason}")

    vendor = json.loads((ROOT / "references/vendor-sha256.json").read_text(encoding="utf-8"))
    notices = "notices/juce-8.0.15/"
    expected = dict(vendor)
    for name, entry in json.loads((ROOT / notices / "sources.json").read_text(encoding="utf-8")).items():
        expected[notices + name] = entry["sha256"]
    for path, digest in expected.items():
        if sha256((ROOT / path).read_bytes()).hexdigest() != digest:
            problems.append(f"{path}: changed upstream content")
    tracked = set(git("ls-files", "third_party").decode().splitlines())
    if tracked != set(vendor):
        problems.append("Third-party file list differs from the reviewed manifest")
    for record in json.loads((ROOT / "references/rom-manifest.json").read_text(encoding="utf-8")):
        for file in ("src/catalog.h", "docs/installation.md"):
            text = (ROOT / file).read_text(encoding="utf-8")
            if record["filename"] not in text or record["sha256"] not in text:
                problems.append(f"{file}: missing ROM identity {record['id']}")
    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1
    print(f"PASS: {len(commits)} commits, {len(seen)} distinct path/blob pairs, "
          f"{len(expected)} vendor and notice hashes")
    return 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-zip", type=Path, help="also check an unprefixed git archive ZIP")
    args = parser.parse_args()
    if audit():
        sys.exit(1)
    if args.source_zip:
        try:
            check_archive(args.source_zip)
        except (ValueError, OSError, zipfile.BadZipFile) as error:
            sys.exit(str(error))
