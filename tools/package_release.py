#!/usr/bin/env python3
"""Package native Release builds. Requires Python only on the build machine."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import plistlib
import posixpath
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import xml.etree.ElementTree as ET
import zipfile

REPO = Path(__file__).resolve().parents[1]
PRODUCT = "U-220 Emulator"

# Adapted from the MIDI Vintage D-20 release tooling.
import audit_source
import check_macos_preview as mac


def run(*args, **kwargs):
    try:
        return subprocess.check_output([str(x) for x in args], text=True, stderr=subprocess.STDOUT, **kwargs).strip()
    except subprocess.CalledProcessError as error:
        if error.output:
            print(error.output, file=sys.stderr)
        raise


def check_release_version(version, tags):
    """Reject a published version even if only its revision tag remains."""
    for tag in tags:
        if re.fullmatch(r"v?" + re.escape(version) + r"(?:-r[0-9]+)?", tag):
            raise ValueError(f"{tag} already uses {version}. Increment the CMake project version.")


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def pe_arch(path):
    with path.open("rb") as f:
        if f.read(2) != b"MZ":
            raise ValueError(f"Not a Windows executable: {path}")
        f.seek(0x3c)
        pointer = f.read(4)
        if len(pointer) != 4:
            raise ValueError(f"Truncated Windows executable: {path}")
        offset = struct.unpack("<I", pointer)[0]
        f.seek(offset)
        if f.read(4) != b"PE\0\0":
            raise ValueError(f"Invalid PE header: {path}")
        header = f.read(2)
        if len(header) != 2:
            raise ValueError(f"Truncated PE header: {path}")
        machine = struct.unpack("<H", header)[0]
    if machine != 0x8664:
        raise ValueError("Windows installer currently supports native x64 builds only")
    return "x64"


def windows_version(path):
    # EncodedCommand avoids shell/path quoting ambiguities. Single quotes within
    # a PowerShell literal are doubled, so a path cannot become executable code.
    literal = str(path).replace("'", "''")
    command = (
        "$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; "
        f"$version = [System.Diagnostics.FileVersionInfo]::GetVersionInfo('{literal}'); "
        "if (-not $version.ProductVersion) { throw 'Missing product version resource' }; "
        "[Console]::Write(('{0}.{1}.{2}.{3}' -f $version.ProductMajorPart, "
        "$version.ProductMinorPart, $version.ProductBuildPart, $version.ProductPrivatePart))"
    )
    encoded = base64.b64encode(command.encode("utf-16-le")).decode("ascii")
    # EncodedCommand can emit CLIXML diagnostics on stderr even on success.
    result = subprocess.run(
        ["powershell.exe", "-NoProfile", "-NonInteractive", "-EncodedCommand", encoded],
        capture_output=True, text=True, check=True,
    )
    version = result.stdout.strip()
    return version.removesuffix(".0") if version.count(".") == 3 else version


def make_zip(stage, output):
    # Use ZipInfo.from_file so executable permission bits survive on macOS.
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED) as z:
        for path in sorted(stage.rglob("*")):
            if path.is_file():
                z.write(path, stage.name + "/" + path.relative_to(stage).as_posix())


def mac_installer(stage, output, version, arch, minimum, work, identity):
    distribution = ET.Element("installer-gui-script", minSpecVersion="2")
    ET.SubElement(distribution, "title").text = PRODUCT
    ET.SubElement(distribution, "options", {"customize": "always", "require-scripts": "false",
                  "hostArchitectures": {"arm64": "arm64", "x64": "x86_64", "universal": "arm64,x86_64"}[arch]})
    ET.SubElement(distribution, "domains", enable_anywhere="false", enable_currentUserHome="false", enable_localSystem="true")
    allowed = ET.SubElement(ET.SubElement(distribution, "volume-check", script="true"), "allowed-os-versions")
    ET.SubElement(allowed, "os-version", min=minimum)
    outline = ET.SubElement(distribution, "choices-outline")
    destinations = {"Standalone": "Applications", "AU": "Library/Audio/Plug-Ins/Components",
                    "VST3": "Library/Audio/Plug-Ins/VST3", "Documentation": "Library/Application Support/U220Emulator"}
    for component, location in destinations.items():
        root = work / (component + "-root")
        shutil.copytree(stage / component, root / location)
        identifier = "org.rolandmidi.u220emulator." + component.lower()
        pkg = work / (component + ".pkg")
        # --component-plist prevents relocation to an old copy of the bundle.
        plist = work / (component + ".plist")
        run("pkgbuild", "--analyze", "--root", root, plist)
        entries = plistlib.loads(plist.read_bytes())
        for entry in entries:
            entry["BundleIsRelocatable"] = False
            entry["BundleOverwriteAction"] = "upgrade"
        plist.write_bytes(plistlib.dumps(entries))
        run("pkgbuild", "--root", root, "--component-plist", plist, "--identifier", identifier,
            "--version", version, "--install-location", "/", pkg)
        ET.SubElement(outline, "line", choice=component)
        choice = ET.SubElement(distribution, "choice", id=component, title=component,
                               start_selected="true", enabled="false" if component == "Documentation" else "true")
        ET.SubElement(choice, "pkg-ref", id=identifier)
        ET.SubElement(distribution, "pkg-ref", id=identifier, version=version).text = pkg.name
    xml = work / "Distribution.xml"
    ET.ElementTree(distribution).write(xml, encoding="utf-8", xml_declaration=True)
    args = ["productbuild", "--distribution", xml, "--package-path", work]
    if identity:
        args += ["--sign", identity]
    run(*args, output)


def windows_files(root, stage, version):
    exe = Path("Standalone") / (PRODUCT + ".exe")
    vst = Path("VST3") / (PRODUCT + ".vst3") / "Contents"
    plugin = vst / "x86_64-win" / (PRODUCT + ".vst3")
    metadata = vst / "Resources/moduleinfo.json"
    for path in (exe, plugin, metadata):
        src = root / path
        if not src.is_file() or src.is_symlink() or root not in src.resolve().parents:
            raise ValueError(f"Unexpected Windows file: {path}")
        if path != metadata:
            pe_arch(src)
            if windows_version(src) != version:
                raise ValueError(f"Version mismatch: {path}")
        else:
            raw = src.read_text(encoding="utf-8")
            info = json.loads(re.sub(r",\s*([}\]])", r"\1", raw))
            if (info["Name"], info["Version"], info["Factory Info"]["Vendor"]) != (PRODUCT, version, "MIDI Vintage"):
                raise ValueError("Incorrect VST3 metadata")
        (stage / path).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, stage / path)


def mac_files(root, stage, version):
    for kind, suffix in mac.FORMATS.items():
        name = PRODUCT + "." + suffix
        src = root / kind / name
        mac.inventory(src, kind)
        dest = stage / kind / name
        dest.parent.mkdir(parents=True)
        run("ditto", "--norsrc", "--noextattr", src, dest)
        mac.check_metadata(dest / "Contents", kind, version)
        mac.check_binary(dest / "Contents" / mac.EXE)
        run("codesign", "--force", "--sign", "-", dest)
        run("codesign", "--verify", "--strict", "--all-architectures", dest)
        mac.inventory(dest, kind)


def documentation(stage, report):
    docs = stage / "Documentation"
    licenses = docs / "Licenses"
    docs.mkdir()
    # Copy only tracked documentation, never local files or ignored media.
    for name in run("git", "ls-files", "docs", "notices", cwd=REPO).splitlines():
        dest = docs / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(REPO / name, dest)
    # Preserve relative links to notices and implementation references outside docs.
    linked = run("git", "ls-files", "third_party/*.md", "third_party/*.txt",
                 "references/*.json", "cmake/*.cmake", "src/pcm_cards.cpp", "CONTRIBUTING.md", cwd=REPO)
    for name in linked.splitlines():
        dest = docs / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(REPO / name, dest)
    licenses.mkdir()
    shutil.copyfile(REPO / "LICENSE", licenses / "U220-LICENSE.txt")
    for name in ("THIRD_PARTY.md", "README.md", "LICENSE", "SECURITY.md"):
        shutil.copyfile(REPO / name, docs / name)
    shutil.copyfile(REPO / "packaging/README.txt", stage / "README.txt")
    shutil.copyfile(REPO / "README.txt", docs / "README.txt")
    shutil.copyfile(stage / "README.txt", docs / "QuickStart.txt")
    # Keep the same offline starting points as the U-110 distribution.
    for source, dest in (("installation.md", "Installation.md"), ("README.md", "Guides.md")):
        def redirect(match):
            link = match.group(1)
            relative, separator, fragment = link.partition("#")
            if not relative or re.match(r"[a-zA-Z][a-zA-Z0-9+.-]*:", relative):
                return match.group(0)
            target = posixpath.normpath(posixpath.join("docs", relative))
            if target.startswith(("../", "/")) or not (docs / target).is_file():
                raise ValueError(f"Missing guide target in {source}: {link}")
            return "](" + target + separator + fragment + ")"

        text = (docs / "docs" / source).read_text(encoding="utf-8")
        (docs / dest).write_text(re.sub(r"\]\(([^)\s]+)\)", redirect, text), encoding="utf-8")
    archive = docs / "U220-Emulator-source.zip"
    run("git", "archive", "--format=zip", "-o", archive, "HEAD", cwd=REPO)
    audit_source.check_archive(archive)
    (docs / "Build-info.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


def checksums(root, paths, target):
    # Preserve LF on Windows so Unix checksum readers see the exact filenames.
    manifest = "".join(f"{digest(p)}  {p.relative_to(root).as_posix()}\n"
                       for p in sorted(paths) if p.is_file())
    target.write_bytes(manifest.encode("utf-8"))


def verify_juce_archive(archive, tree, baseline):
    """Check the pinned offline archive and every file in the build dependency."""
    if digest(archive) != baseline["archive_sha256"]:
        raise ValueError("JUCE archive checksum mismatch")
    files = {}
    for path in tree.rglob("*"):
        if path.is_symlink() or not (path.is_dir() or path.is_file()):
            raise ValueError("Unexpected entry in JUCE tree")
        if path.is_file():
            files[path.relative_to(tree).as_posix()] = path
    if len(files) != baseline["source_files"]:
        raise ValueError("JUCE file count mismatch")
    prefix = "JUCE-" + baseline["version"] + "/"
    with tarfile.open(archive, "r:gz") as source:
        for entry in source:
            if entry.isdir():
                continue
            path = files.pop(entry.name.removeprefix(prefix), None)
            if not entry.isfile() or not entry.name.startswith(prefix) or path is None:
                raise ValueError("Unexpected JUCE archive member")
            with source.extractfile(entry) as stream:
                if stream.read() != path.read_bytes():
                    raise ValueError("JUCE source mismatch: " + entry.name)
    if files:
        raise ValueError("Unverified files in JUCE tree")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", required=True, type=Path)
    parser.add_argument("--installers", action="store_true", help="produce installer and ZIP instead of dry run")
    parser.add_argument("--juce-archive", type=Path, help="verify offline JUCE against the pinned archive")
    args = parser.parse_args()
    build = args.build.resolve()
    if sys.platform not in ("darwin", "win32"):
        raise ValueError("Use macOS or Windows")
    apple = sys.platform == "darwin"
    if run("git", "status", "--porcelain", cwd=REPO):
        raise ValueError("Use a clean committed checkout")
    if audit_source.audit():
        raise ValueError("Source audit failed")
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    if not apple and "U220_STATIC_MSVC_RUNTIME:BOOL=ON" not in cache:
        raise ValueError("Static Windows runtime required")
    version = re.search(r"project\(RolandU220 VERSION ([\d.]+)", (REPO / "CMakeLists.txt").read_text())[1]
    baseline = json.loads((REPO / "references/juce-baseline.json").read_text())
    platform = "macOS-universal" if apple else "Windows-x64"
    label = f"U220Emulator-{version}-{platform}"
    report = dict(version=version, platform=platform, source=run("git", "rev-parse", "HEAD", cwd=REPO),
                  juce_baseline=baseline["commit"], rom_images_included=False,
                  signing="ad hoc bundles, unsigned installer" if apple else "unsigned")
    if args.installers:
        check_release_version(version, run("git", "tag", "--list", cwd=REPO).splitlines())
        if "U220_ENABLE_SANITIZERS:BOOL=OFF" not in cache or "U220_TEST_ROM_DIR:PATH=\n" not in cache:
            raise ValueError("Use a clean release build without private fixtures or sanitizers")
        home = Path(re.search(r"^CMAKE_HOME_DIRECTORY:INTERNAL=(.+)$", cache, re.M)[1])
        juce = Path(re.search(r"^U220_JUCE_SOURCE_DIR:PATH=(.+)$", cache, re.M)[1])
        if home.resolve() != REPO:
            raise ValueError("Build belongs to a different source checkout")
        if args.juce_archive:
            verify_juce_archive(args.juce_archive, juce.resolve(), baseline)
            report["juce_archive_sha256"] = baseline["archive_sha256"]
        elif run("git", "rev-parse", "HEAD", cwd=juce) != baseline["commit"] or run(
                "git", "status", "--porcelain", cwd=juce):
            raise ValueError("Use this checkout and a clean pinned JUCE checkout")
    with tempfile.TemporaryDirectory(prefix="u220-preview-") as tmp:
        work = Path(tmp)
        stage = work / label
        root = build / "plugin/U220Emulator_artefacts/Release"
        (mac_files if apple else windows_files)(root, stage, version)
        documentation(stage, report)
        checksums(stage, stage.rglob("*"), stage / "SHA256SUMS.txt")
        print(json.dumps(report, indent=2))
        if not args.installers:
            print("Dry run passed. Temporary payload will be removed.")
            return
        output = build / "packages"
        output.mkdir()
        installer = output / (label + (".pkg" if apple else "-Setup.exe"))
        if apple:
            mac_installer(stage, installer, version, "universal", "11.0", work, None)
        else:
            run("ISCC.exe", f"/DAppIcon={build / 'plugin/U220Emulator_artefacts/JuceLibraryCode/icon.ico'}",
                f"/DPayloadDir={stage}", f"/DReleaseVersion={version}",
                f"/DOutputDir={output}", f"/DOutputName={label}-Setup",
                REPO / "packaging/windows/U220Emulator.iss")
        archive = output / (label + ".zip")
        make_zip(stage, archive)
        checksums(output, [archive, installer], output / (label + "-SHA256SUMS.txt"))


if __name__ == "__main__":
    main()
