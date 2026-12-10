import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

from ExportGameIcons import export


def cache_bytes(version, *icons):
    result = struct.pack("<4sII", b"HFIC", version, len(icons))
    for kind, name, width, height, channels, pixels in icons:
        name = name.encode("utf-8")
        result += struct.pack("<BB", kind, len(name)) + name + struct.pack("<HH", width, height)
        if version == 2:
            result += bytes([channels])
        result += pixels
    return result


def read_pixels(path):
    png = path.read_bytes()
    if png[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path} is not a PNG")
    width, height, depth, color = struct.unpack_from(">IIBB", png, 16)
    length, kind = struct.unpack_from(">I4s", png, 33)
    if (depth, color, kind) != (8, 6, b"IDAT"):
        raise ValueError(f"{path} is not an 8-bit RGBA PNG with image data")
    return (width, height), zlib.decompress(png[41:41 + length])


class ExportGameIconsTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        folder = Path(temporary.name)
        self.cache = folder / "game-icons.bin"
        self.output = folder / "export"

    def test_cli_exports_rgba_and_both_stratagem_layers(self):
        self.cache.write_bytes(cache_bytes(
            2,
            (2, "Example", 2, 2, 1, bytes([0, 128, 255, 64])),
            (3, "Example", 1, 1, 1, b"\x99"),
            (4, "Example", 1, 1, 4, b"\x10\x20\x30\x40"),
        ))
        command = [sys.executable, str(Path(__file__).with_name("ExportGameIcons.py")), str(self.cache), str(self.output)]
        result = subprocess.run(command, check=True, capture_output=True, text=True)
        self.assertIn("Exported 3 PNGs", result.stdout)
        self.assertEqual(read_pixels(self.output / "stratagems" / "category" / "Example.png"), (
            (2, 2), b"\0\xff\xff\xff\0\xff\xff\xff\x80\0\xff\xff\xff\xff\xff\xff\xff\x40",
        ))
        self.assertEqual(read_pixels(self.output / "stratagems" / "white" / "Example.png"), ((1, 1), b"\0\xff\xff\xff\x99"))
        self.assertEqual(read_pixels(self.output / "boosters" / "Example.png"), ((1, 1), b"\0\x10\x20\x30\x40"))

    def test_legacy_masks_get_safe_distinct_filenames(self):
        self.cache.write_bytes(cache_bytes(
            1, (0, "CON", 1, 1, 1, b"\x55"), (0, "_con", 1, 1, 1, b"\x66"),
            (0, "../weapon", 1, 1, 1, b"\x77"),
        ))
        self.assertEqual(export(self.cache, self.output), 3)
        self.assertEqual(read_pixels(self.output / "weapons" / "_CON.png"), ((1, 1), b"\0\xff\xff\xff\x55"))
        self.assertEqual(read_pixels(self.output / "weapons" / "_con (2).png"), ((1, 1), b"\0\xff\xff\xff\x66"))
        self.assertTrue((self.output / "weapons" / "_weapon.png").is_file())
        with self.assertRaises(FileExistsError):
            export(self.cache, self.output)

    def test_bad_cache_does_not_create_an_output_folder(self):
        valid = cache_bytes(2, (0, "Example", 1, 1, 1, b"\xff"))
        for data, error in (
            (b"WXYZ" + valid[4:], "expected HFIC"),
            (cache_bytes(3), "Unsupported icon cache version"),
            (valid[:-1], "Truncated cache: expected icon 1 pixels"),
        ):
            with self.subTest(error=error):
                self.cache.write_bytes(data)
                with self.assertRaisesRegex(ValueError, error):
                    export(self.cache, self.output)
                self.assertFalse(self.output.exists())
