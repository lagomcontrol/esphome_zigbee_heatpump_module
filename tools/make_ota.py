#!/usr/bin/env python3
"""Wrap an app image as a Zigbee OTA file and write the Zigbee2MQTT index entry for it.

    tools/make_ota.py <firmware.ota.bin> <version> <out dir> [--url-prefix PREFIX]

Writes heatpump_zigbee_<version>.ota and index.json. The index `url` is PREFIX + file name: a path relative to
Zigbee2MQTT's data folder, or an https:// URL.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parent.parent
YAML = ROOT / "lagom-heatpump-zigbee.yaml"


def yaml_value(key):
    return re.search(rf"^\s+{key}: \"?([^\"\s]+)", YAML.read_text(), re.M).group(1)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("app", type=Path)
    ap.add_argument("version")
    ap.add_argument("out", type=Path)
    ap.add_argument("--url-prefix", default="")
    args = ap.parse_args()

    app = args.app.read_bytes()
    # App image magic, and no partition table inside: the factory image must never be sent over the air
    if app[0] != 0xE9 or app[0x8000:0x8002] == b"\xaa\x50" or struct.unpack_from("<I", app, 32)[0] != 0xABCD5432:
        raise SystemExit(f"{args.app} is not an app image (use firmware.ota.bin, not firmware.factory.bin)")

    manuf = int(yaml_value("manufacturer_code"), 16)
    image_type = int(yaml_value("image_type"), 16)
    model = yaml_value("model")
    major, minor, patch = (int(p) for p in args.version.split("."))
    file_version = major << 24 | minor << 16 | patch << 8  # same as components/zigbee_ota/__init__.py
    title = f"{model} {args.version}"

    element = struct.pack("<HI", 0x0000, len(app)) + app
    header = struct.pack(
        "<IHHHHHIH32sI", 0x0BEEF11E, 0x0100, 56, 0, manuf, image_type, file_version, 2, title.encode(), 56 + len(element)
    )
    data = header + element

    args.out.mkdir(parents=True, exist_ok=True)
    name = f"heatpump_zigbee_{args.version}.ota"
    (args.out / name).write_bytes(data)
    index = [
        {
            "fileName": name,
            "fileVersion": file_version,
            "fileSize": len(data),
            "url": args.url_prefix + name,
            "imageType": image_type,
            "manufacturerCode": manuf,
            "sha512": hashlib.sha512(data).hexdigest(),
            "otaHeaderString": title.ljust(32, "\0"),
            "modelId": model,
        }
    ]
    (args.out / "index.json").write_text(json.dumps(index, indent=2) + "\n")
    print(f"{args.out / name}: {len(data)} bytes, file version 0x{file_version:08X}")


if __name__ == "__main__":
    main()
