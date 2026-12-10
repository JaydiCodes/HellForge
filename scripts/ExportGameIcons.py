"""Export the local HellForge editor icon cache as individual PNGs."""

import argparse
import re
import struct
import zlib
from pathlib import Path
from typing import BinaryIO, NamedTuple

CATEGORIES = {
    0: "weapons", 1: "throwables", 2: "stratagems/category", 3: "stratagems/white",
    4: "boosters", 5: "passives", 7: "factions", 8: "difficulties",
}


class Icon(NamedTuple):
    kind: int
    name: str
    width: int
    height: int
    channels: int
    pixels: bytes


def read_exact(cache: BinaryIO, size: int, field: str) -> bytes:
    data = cache.read(size)
    if len(data) != size:
        raise ValueError(f"Truncated cache: expected {field}")
    return data


def read_icons(path: Path) -> list[Icon]:
    with path.open("rb") as cache:
        magic, version, count = struct.unpack("<4sII", read_exact(cache, 12, "cache header"))
        if magic != b"HFIC":
            raise ValueError("Not a HellForge icon cache (expected HFIC)")
        if version not in (1, 2):
            raise ValueError(f"Unsupported icon cache version: {version}")

        icons = []
        for index in range(1, count + 1):
            record = f"icon {index}"
            kind, length = read_exact(cache, 2, f"{record} header")
            name = read_exact(cache, length, f"{record} name").decode("utf-8")
            width, height = struct.unpack("<HH", read_exact(cache, 4, f"{record} dimensions"))
            channels = read_exact(cache, 1, f"{record} channel count")[0] if version == 2 else 1
            if kind not in CATEGORIES or not (1 <= width <= 1024 and 1 <= height <= 1024) or channels not in (1, 4):
                raise ValueError(f"Invalid {record} ({name!r}): kind {kind}, {width}x{height}, {channels} channels")
            pixels = read_exact(cache, width * height * channels, f"{record} pixels")
            icons.append(Icon(kind, name, width, height, channels, pixels))
        if cache.read(1):
            raise ValueError("Unexpected data after the last icon")
        return icons


def png_chunk(kind: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def encode_png(icon: Icon) -> bytes:
    # The editor treats a single channel as the alpha of a white sprite, not as grayscale color.
    pixels = icon.pixels
    if icon.channels == 1:
        rgba = bytearray(b"\xff" * (len(pixels) * 4))
        rgba[3::4] = pixels
        pixels = bytes(rgba)
    stride = icon.width * 4
    rows = b"".join(b"\0" + pixels[start:start + stride] for start in range(0, len(pixels), stride))
    header = struct.pack(">IIBBBBB", icon.width, icon.height, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", header) + png_chunk(b"IDAT", zlib.compress(rows)) + png_chunk(b"IEND", b"")


def icon_stem(name: str) -> str:
    stem = re.sub(r'[<>:"/\\|?*\x00-\x1f]', "_", name).strip(" .") or "unnamed"
    device = stem.split(".", 1)[0].rstrip().upper()
    if re.fullmatch(r"CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|(?:COM|LPT)[1-9\u00b9\u00b2\u00b3]", device):
        stem = "_" + stem
    return stem


def export(cache: Path, output: Path) -> int:
    icons = read_icons(cache)
    output.mkdir(parents=True)
    used: set[tuple[str, str]] = set()
    for icon in icons:
        category = CATEGORIES[icon.kind]
        folder = output / category
        folder.mkdir(parents=True, exist_ok=True)
        stem = icon_stem(icon.name)
        filename = f"{stem}.png"
        suffix = 2
        while (category, filename.casefold()) in used:
            filename = f"{stem} ({suffix}).png"
            suffix += 1
        used.add((category, filename.casefold()))
        with (folder / filename).open("xb") as image:
            image.write(encode_png(icon))
    return len(icons)


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Export every sprite in a local HellForge icon cache as a PNG, grouped by category.",
        epilog="Stratagems keep their category and white masks in separate subfolders. "
               "The cache contains selected HUD icons, not all game assets. Keep the PNGs local.",
    )
    parser.add_argument("cache", type=Path, help=r"path to <installation>\mods\hellforge-editor\game-icons.bin")
    parser.add_argument("output", type=Path, help="new folder for the PNGs (must not already exist)")
    args = parser.parse_args()
    try:
        count = export(args.cache, args.output)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"Exported {count} PNGs to {args.output.resolve()}")


if __name__ == "__main__":
    main()
