import tempfile
import unittest
from pathlib import Path

from CheckStratagemPackages import SLOTS_MARKER, audit, read_slots


class StratagemPackageTests(unittest.TestCase):
    def test_missing_secondary_dependency_and_unknown_rows(self):
        known, other = "0x00000000000000AB", "0x00000000000000CD"
        names = ["Mixed", "Listed", "Unobserved", "Incomplete"]
        build = {"buildId": "123", "gameDllSha256": "fixture"}
        catalog = {"build": "123", "stratagems": {name: {} for name in names}}
        refs = {"build": "123", "packages": {known: "fixture"}}
        slots = {"source": {"gameDllSha256": "fixture"},
                 "beacon": {"observed": {"Mixed": {"id": 2}, "Listed": {"id": 3}, "Incomplete": {"id": 4}}},
                 "callInPackages": {"2": [{"package": known}, {"package": other}, {"package": other}],
                                    "3": [{"package": known.lower()}], "4": [{"package": known}]},
                 "callInIncomplete": ["Incomplete"]}
        self.assertEqual(list(audit(slots, catalog, refs, build)), [
            ("UNKNOWN", "Incomplete", "incomplete dependency record"), ("LISTED", "Listed", known),
            ("MISSING", "Mixed", other), ("UNKNOWN", "Unobserved", "no recorded packages")])
        refs["build"] = "124"
        with self.assertRaisesRegex(ValueError, "supported game build"):
            list(audit(slots, catalog, refs, build))

    def test_reads_only_the_length_delimited_slot_table(self):
        source = SLOTS_MARKER + b'\nreturn {["fixture"]=1}\n'
        record = len(source).to_bytes(4, "little") + b"\x02\0\0\0" + source
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "runtime.patch_0"
            path.write_bytes(b"other module\0" + record + b"\0next module")
            self.assertEqual(read_slots(path), {"fixture": 1})
            path.write_bytes(record[:-4])
            with self.assertRaisesRegex(ValueError, "length"):
                read_slots(path)
            path.write_bytes(record + record)
            with self.assertRaisesRegex(ValueError, "exactly one"):
                read_slots(path)
