"""Validate the channel and optionally verify or package both Arduino images."""

import argparse
from pathlib import Path
import re
import struct


ROOT = Path(__file__).resolve().parents[1]
REPOSITORY = "omarszn/AeroLights-Cube"
API = f"https://api.github.com/repos/{REPOSITORY}/releases/latest"
TARGETS = {
    "AircraftLights": ("AircraftLights-ESP32S3.bin", 9, "aircraftlights", 4210),
    "AeroCube": ("AeroCube-ESP32.bin", 0, "aerocube", 4211),
}


def require(condition, reason):
    if not condition:
        raise SystemExit(reason)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--tag")
    parser.add_argument("--binaries", type=Path)
    parser.add_argument("--package-from", type=Path, help="Arduino build directory containing lights/ and cube/")
    args = parser.parse_args()
    if args.package_from and not args.binaries:
        parser.error("--package-from needs --binaries as the destination")
    images = {}
    lib = ROOT / "libraries/AeroLightsOTA"
    header = (lib / "src/AeroLightsOTA.h").read_text(encoding="utf-8")
    macros = dict(re.findall(r'^#define (\w+) "([^"]+)"$', header, re.M))
    require(f"{macros['AERO_OWNER']}/{macros['AERO_PROJECT']}" == REPOSITORY, "Wrong release source")
    version = macros["FW_VERSION"]
    require(re.fullmatch(r"\d+\.\d+\.\d+", version), "Invalid FW_VERSION")
    require(f"version={version}" in (lib / "library.properties").read_text().splitlines(),
            "Update library.properties to match FW_VERSION")
    if args.tag:
        require(args.tag == "v" + version, f"Push the matching tag v{version}")
    for board, (filename, chip_id, hostname, port) in TARGETS.items():
        path = ROOT / board
        sketch = (path / f"{board}.ino").read_text(encoding="utf-8")
        require("#include <AeroLightsOTA.h>" in sketch, f"{board} not using the shared updater")
        require(f'"{hostname}"' in sketch and f"UDP_PORT = {port};" in sketch, f"{board} LAN settings changed")
        for source in [*path.glob("*.ino"), *path.glob("*.h")]:
            text = source.read_text(encoding="utf-8")
            require(not any(old in text for old in ("AircraftLights-MSFS24", "AeroCube-MSFS24",
                                                     "setInsecure(", "jsonFindBinDownloadUrl")),
                    f"Legacy updater in {source}")
        if args.binaries:
            source = args.binaries / filename
            if args.package_from:
                subdir = "lights" if board == "AircraftLights" else "cube"
                source = args.package_from / subdir / f"{board}.ino.bin"
            require(source.is_file(), f"Missing application: {source}")
            image = source.read_bytes()
            require(len(image) >= 36 and image[0] == 0xE9 and 1 <= image[1] <= 16 and
                    struct.unpack_from("<I", image, 32)[0] == 0xABCD5432,
                    f"{filename}: not an ESP application")
            require(struct.unpack_from("<H", image, 12)[0] == chip_id, f"{filename}: wrong chip")
            require(f"AeroLights-Cube/{version}\0".encode() in image, f"{filename}: stale build, expected v{version}")
            require(API.encode() in image and filename.encode() in image, f"{filename}: wrong OTA destination")
            require(not any(other.encode() in image for other, *_ in TARGETS.values() if other != filename),
                    f"{filename}: contains the other board's asset name")
            images[filename] = image
        print(f"{board}: {hostname}.local:{port} -> {REPOSITORY} v{version} / {filename}")
    if args.package_from:
        # Do not publish a partial pair if validation of either application fails.
        args.binaries.mkdir(parents=True, exist_ok=True)
        for filename, image in images.items():
            (args.binaries / filename).write_bytes(image)


if __name__ == "__main__":
    main()
