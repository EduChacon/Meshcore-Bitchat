#!/usr/bin/env python3
"""Writes build.json for the flasher: the release version (variants/bitchat/platformio.ini), the boards a
release publishes (tools/bitchat/main_targets.txt), each marked esp32 or nrf52 by the bridge section its
environment uses, and the country packages the release carries (--regions: keys of tools/bitchat/regions.json,
written as the titles that name the packages; Brasil alone by default, as a release of the main boards)."""

import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def environments(ini_text):
    """Each [env:...] section's name and text (up to the next section of any kind: the [bitchat_bridge_nrf52]
    after the last ESP32 environment is not part of it)."""
    parts = re.split(r"^\[([^\]]+)\]\s*$", ini_text, flags=re.M)
    sections = {parts[i]: parts[i + 1] for i in range(1, len(parts) - 1, 2)}
    return {name[len("env:"):]: text for name, text in sections.items() if name.startswith("env:")}


def kind(env, sections):
    """ "esp32" or "nrf52": the bridge section the environment `env` uses."""
    text = sections.get(env)
    if text is None:
        raise SystemExit(f"{env} is not in variants/bitchat/platformio.ini")
    if "bitchat_bridge_nrf52" in text:
        return "nrf52"
    if "bitchat_bridge_esp32" in text:
        return "esp32"
    raise SystemExit(f"{env}: neither an ESP32 nor an nRF52 bridge environment")


DEFAULT_REGIONS = ["brasil"]


def region_titles(keys, root=ROOT):
    """The titles of the regions.json entries `keys` ("brasil eua" or ["brasil", "eua"]), in the file's order."""
    known = json.loads((root / "tools/bitchat/regions.json").read_text(encoding="utf-8"))
    wanted = [key for item in keys for key in re.split(r"[\s,]+", item) if key]
    unknown = [key for key in wanted if key not in known]
    if unknown:
        raise SystemExit(f"unknown region(s) {', '.join(unknown)}; known: {', '.join(known)}")
    return [radio["title"] for key, radio in known.items() if key in wanted]


def build(root=ROOT, regions=DEFAULT_REGIONS):
    ini = (root / "variants/bitchat/platformio.ini").read_text(encoding="utf-8")
    version = re.search(r"FIRMWARE_VERSION='\"([^\"]+)\"", ini).group(1)
    sections = environments(ini)
    targets = [
        line.strip()
        for line in (root / "tools/bitchat/main_targets.txt").read_text(encoding="utf-8").splitlines()
        if line.strip() and not line.startswith("#")
    ]
    devices = [{"env": env, "kind": kind(env, sections)} for env in targets]
    return {"version": version, "devices": devices, "regions": region_titles(regions, root)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--regions", nargs="+", default=DEFAULT_REGIONS,
                        help="the countries the release packs, as keys of tools/bitchat/regions.json (default: brasil)")
    args = parser.parse_args()
    data = build(regions=args.regions)
    args.output.write_text(json.dumps(data, indent=1), encoding="utf-8")
    print(f"{data['version']}: {len(data['devices'])} devices; countries: {', '.join(data['regions']) or 'none'}")


if __name__ == "__main__":
    main()
