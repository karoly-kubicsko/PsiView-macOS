#!/usr/bin/env python3
"""Puts a release together from what CI has built.

    .github/release.py BUILT RELEASE

BUILT is a folder with the application for macOS (ΨView.app.zip) and the packages for Linux. All of them, and the places in the
project where the version stands, must have the same version, and CHANGELOG.md must describe it. The folder RELEASE gets

    files/      what is offered for download, under names without Ψ, which GitHub does not keep
    notes.md    the text of the release
    version     1.0 for 1.0.0, 1.0.1 for 1.0.1: the tag is v1.0, as in ΨLab
"""
import os
import plistlib
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def only(paths, what):
    paths = list(paths)
    if len(paths) != 1:
        sys.exit(f"{what}: {len(paths)} files, not one: {', '.join(str(p) for p in paths)}")
    return paths[0]


def in_file(name, pattern):
    found = re.search(pattern, (ROOT / name).read_text(encoding="utf-8"), re.M)
    if not found:
        sys.exit(f"{name}: no version found")
    return found.group(1)


def main(built, release):
    app = only(built.rglob("*.app.zip"), "application for macOS")
    deb = only(built.rglob("*.deb"), "package for Ubuntu")
    archive = only(built.rglob("*.tar.gz"), "archive for Linux")

    with zipfile.ZipFile(app) as z:
        info = only((n for n in z.namelist() if re.fullmatch(r"[^/]+\.app/Contents/Info\.plist", n)), "Info.plist")
        in_app = plistlib.loads(z.read(info))["CFBundleShortVersionString"]
    versions = {
        "CMakeLists.txt": in_file("CMakeLists.txt", r"^project\(PsiView VERSION ([\d.]+)"),
        "macos/project.yml": in_file("macos/project.yml", r'^ *MARKETING_VERSION: "([\d.]+)"'),
        "the newest release in the metainfo file": in_file("linux/data/org.psilab.PsiView.metainfo.xml", r'<release version="([\d.]+)"'),
        app.name: in_app,
        deb.name: subprocess.run(["dpkg-deb", "--field", str(deb), "Version"], check=True, capture_output=True, text=True).stdout.strip(),
        archive.name: re.sub(r"^psiview-([\d.]+)-Linux\.tar\.gz$", r"\1", archive.name),
    }
    if len(set(versions.values())) != 1:
        sys.exit("the versions differ:\n" + "\n".join(f"  {v:10} {where}" for where, v in versions.items()))
    full = versions["CMakeLists.txt"]
    if not re.fullmatch(r"\d+\.\d+\.\d+", full):
        sys.exit(f"{full}: a version has three numbers")
    version = full.removesuffix(".0")

    changes = re.search(rf"^## {re.escape(version)}\n(.*?)(?=^## |\Z)", (ROOT / "CHANGELOG.md").read_text(encoding="utf-8"), re.M | re.S)
    if not changes or not changes.group(1).strip():
        sys.exit(f"CHANGELOG.md does not describe the version {version}")

    files = release / "files"
    files.mkdir(parents=True)
    zipped = f"PsiView-{version}.app.zip"
    shutil.copy(app, files / zipped)
    for f in (deb, archive):
        shutil.copy(f, files)

    origin = ""
    if "GITHUB_SHA" in os.environ:
        address = f"{os.environ['GITHUB_SERVER_URL']}/{os.environ['GITHUB_REPOSITORY']}"
        commit, run = os.environ["GITHUB_SHA"], os.environ["GITHUB_RUN_ID"]
        origin = f", built and tested from [{commit[:7]}]({address}/commit/{commit}) by [this run]({address}/actions/runs/{run})"
    (release / "notes.md").write_text(f"""\
ΨView {version} for macOS and Linux{origin}.

| System | File |
|---|---|
| macOS 14 and later, Apple silicon and Intel | `{zipped}` |
| Ubuntu 24.04 and later, x86-64 | `{deb.name}` |
| Other Linux systems, x86-64, with glibc 2.38, GTK 4.14 and libadwaita 1.5 | `{archive.name}` |

**macOS:** unzip the file and move ΨView to *Applications*. It is not notarised by Apple, so macOS stops it the first time: open it once, then choose *Open Anyway* in *System Settings ▸ Privacy & Security*.

**Ubuntu:** `sudo apt install ./{deb.name}` in the folder of the file.

**Other Linux systems:** unpack the archive and start `usr/bin/psiview` in it.

## What is new in {version}

{changes.group(1).strip()}
""", encoding="utf-8")
    (release / "version").write_text(version + "\n", encoding="utf-8")
    print(f"ΨView {version}:")
    for f in sorted(files.iterdir()):
        print(f"  {f.stat().st_size:9} {f.name}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(Path(sys.argv[1]), Path(sys.argv[2]))
