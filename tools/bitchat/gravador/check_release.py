#!/usr/bin/env python3
"""Checks a release folder before it is published: it must hold exactly what the release promises.

    python tools/bitchat/gravador/check_release.py <folder> --build build.json --targets '["env", ...]'
        [--wadamesh brasil] [--flasher Gravador-Bitchat-Windows.zip ...] [--optional-flasher <zip> ...]

- each built environment (--targets): <env>.bin and <env>-merged.bin (ESP32), or <env>.uf2 and <env>.zip (nRF52);
- the flasher's build.json (make_build_json.py, with the release's --regions): its version, its devices among the
  built environments, and one country ZIP per region it lists, holding every built environment's files under its
  own SHA256SUMS (the flasher takes the complete image of a device from there);
- the WadaMesh T-Deck files of integrations/wadamesh/wadamesh.json, for the region it was built with;
- the flasher zips (--flasher must be there; --optional-flasher may be);
- SHA256SUMS, when present, with the right sum of every other file and nothing else.
Any other file is also an error. Each problem is printed as a GitHub error line, and the exit code is 1.
"""

import argparse
import hashlib
import io
import json
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE))
import gravador_core as core  # noqa: E402
import make_build_json  # noqa: E402


def files_of(env, kind):
    return [f"{env}.uf2", f"{env}.zip"] if kind == "nrf52" else [f"{env}.bin", f"{env}-merged.bin"]


def check(folder, build, targets, kinds, wadamesh=(), flashers=(), optional=()):
    """The problems of the release folder `folder` (a list of sentences; empty when all is in place)."""
    folder = Path(folder)
    present = {path.name for path in folder.iterdir() if path.is_file()}
    problems = []
    expected = set()

    for env in targets:
        expected.update(files_of(env, kinds[env]))
    for device in build.get("devices", []):
        if device["env"] not in targets:
            problems.append(f"{device['env']}: offered by the flasher but not built")
        elif device["kind"] != kinds[device["env"]]:
            problems.append(f"{device['env']}: the flasher takes it for {device['kind']}")

    version = build.get("version", "")
    if not version:
        problems.append("build.json has no version")
    if not build.get("regions"):
        problems.append("build.json lists no country package")
    for title in build.get("regions", []):
        name = core.country_zip(version, title)
        expected.add(name)
        if name in present:
            problems += [f"{name}: {problem}" for problem in check_country((folder / name).read_bytes(), targets, kinds)]

    expected.update(wadamesh)
    expected.update(flashers)
    for name in sorted(expected - present):
        problems.append(f"{name}: missing")

    allowed = expected | set(optional) | {"SHA256SUMS"}
    for name in sorted(present - allowed):
        problems.append(f"{name}: not expected in the release")

    if "SHA256SUMS" in present:
        sums = core.parse_sums((folder / "SHA256SUMS").read_text(encoding="utf-8", errors="replace"))
        for name in sorted(present - {"SHA256SUMS"}):
            if sums.get(name) != hashlib.sha256((folder / name).read_bytes()).hexdigest():
                problems.append(f"{name}: not in SHA256SUMS, or with another sum")
        for name in sorted(set(sums) - present):
            problems.append(f"SHA256SUMS lists {name}, which is not in the release")
    return problems


def check_country(archive, targets, kinds):
    """The problems of one country ZIP: every built environment's files, each with its sum in the ZIP's own
    SHA256SUMS."""
    problems = []
    with zipfile.ZipFile(io.BytesIO(archive)) as package:
        members = {Path(member).name: member for member in package.namelist()}
        if "SHA256SUMS" not in members:
            return ["no SHA256SUMS inside"]
        sums = core.parse_sums(package.read(members["SHA256SUMS"]).decode("utf-8", "replace"))
        for env in targets:
            for name in files_of(env, kinds[env]):
                if name not in members:
                    problems.append(f"{name} missing inside")
                elif sums.get(name) != hashlib.sha256(package.read(members[name])).hexdigest():
                    problems.append(f"{name} inside: not in its SHA256SUMS, or with another sum")
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--build", type=Path, required=True, help="build.json from make_build_json.py")
    parser.add_argument("--targets", required=True, help="the built environments, as a JSON list")
    parser.add_argument("--wadamesh", default="", help="the region the WadaMesh T-Deck firmware was built with")
    parser.add_argument("--flasher", action="append", default=[], help="a flasher zip the release must have")
    parser.add_argument("--optional-flasher", action="append", default=[], help="a flasher zip it may have")
    args = parser.parse_args()
    build = json.loads(args.build.read_text(encoding="utf-8"))
    targets = json.loads(args.targets)
    sections = make_build_json.environments((ROOT / "variants/bitchat/platformio.ini").read_text(encoding="utf-8"))
    kinds = {env: make_build_json.kind(env, sections) for env in targets}
    wadamesh = []
    if args.wadamesh:
        pin = json.loads((ROOT / "integrations/wadamesh/wadamesh.json").read_text(encoding="utf-8"))
        name = f"{pin['output']}-{args.wadamesh}"
        wadamesh = [f"{name}.bin", f"{name}-merged.bin"]
    problems = check(args.folder, build, targets, kinds, wadamesh, args.flasher, args.optional_flasher)
    for problem in problems:
        print(f"::error title=Release files::{problem}")
    count = sum(1 for path in args.folder.iterdir() if path.is_file())
    if problems:
        print(f"{len(problems)} problem(s) in {count} files: nothing is published")
        return 1
    print(f"{count} files, as promised: {len(targets)} environments, {len(build['regions'])} country package(s), "
          f"{len(wadamesh)} WadaMesh files, {len(args.flasher)} flasher(s)"
          f" + {sum(1 for name in args.optional_flasher if (args.folder / name).exists())} optional")
    return 0


if __name__ == "__main__":
    sys.exit(main())
