#!/usr/bin/env python3
"""Synthetic regression tests; no proprietary save files are included."""
import base64
import importlib.util
import json
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest import mock
import zlib

spec = importlib.util.spec_from_file_location("vita", Path(__file__).with_name("import_vita_save.py"))
vita = importlib.util.module_from_spec(spec)
spec.loader.exec_module(vita)


def encoded(doc, compressed=True):
    plain = json.dumps(doc, separators=(",", ":")).encode()
    key = b"mediavision"
    out = bytearray()
    for byte in plain:
        for nibble in (byte >> 4, byte & 15):
            out.append(((nibble ^ key[len(out) % len(key)]) - 1) & 255)
    body = bytes(out)
    if compressed:
        body = zlib.compress(body)
        body = b"^q7@#=0TmLx3MC5$" + struct.pack("<I", len(body)) + body
    return struct.pack("<I", len(body)) + body


class ImportTests(unittest.TestCase):
    def test_decode_cr3_compressed_and_plain(self):
        doc = {"name": "A name with spaces", "flags": [1, 1000], "text": "日本語"}
        for compressed in (True, False):
            self.assertEqual(vita.cr3_json(encoded(doc, compressed)), doc)

    def test_cr3_trailing_bytes_are_outside_payload(self):
        self.assertEqual(vita.cr3_json(encoded({"ok": True}) + b"old data"), {"ok": True})

    def test_cr3_truncation_and_bad_nibbles_rejected(self):
        with self.assertRaises(vita.InvalidSave):
            vita.cr3_json(encoded({"ok": True})[:-1])
        # (the first pair made to decode to nibbles 0 and 123 - 0 * 16 + 123 is "{" - so only the nibble
        # check can reject it: the rest still decodes to valid JSON)
        bad = bytearray(encoded({"ok": True}, compressed=False))
        key = b"mediavision"
        bad[4] = ((0 ^ key[0]) - 1) & 255
        bad[5] = ((123 ^ key[1]) - 1) & 255
        with self.assertRaises(vita.InvalidSave):
            vita.cr3_json(bytes(bad))

    def test_cr3_nested_play_payload(self):
        doc = {"flags": [1, 2]}
        text = base64.b64encode(zlib.compress(json.dumps(doc).encode()))
        key = b"mediavision"
        out = bytearray()
        for byte in text:
            for nibble in (byte >> 4, byte & 15):
                out.append(((nibble ^ key[len(out) % len(key)]) - 1) & 255)
        self.assertEqual(vita.cr3_json(struct.pack("<I", len(out)) + out), doc)

    def test_bad_crc_is_rejected(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder) / "save.bin"
            d = bytearray(0x910)
            struct.pack_into("<H", d, 2, 0x3f6)
            struct.pack_into("<H", d, 0, vita.crc(d))
            p.write_bytes(d)
            self.assertEqual(vita.binary(p, len(d)), d)
            d[100] ^= 1
            p.write_bytes(d)
            with self.assertRaises(vita.InvalidSave):
                vita.binary(p, len(d))

    def test_existing_saves_need_replace_and_get_backups(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            (p / "save1.txt").write_text("old")
            with self.assertRaises(vita.InvalidSave):
                vita.install({"save1.txt": "new"}, p)
            self.assertEqual((p / "save1.txt").read_text(), "old")
            backup = vita.install({"save1.txt": "new"}, p, True)
            self.assertEqual((backup / "save1.txt").read_text(), "old")
            self.assertEqual((p / "save1.txt").read_text(), "new")

    def test_failed_replacement_restores_previous_saves(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            (p / "save1.txt").write_text("old1")
            (p / "save2.txt").write_text("old2")
            original = Path.replace
            def fail_second(source, target):
                if source.name == "save2.txt":
                    raise OSError("simulated full disk")
                return original(source, target)
            with mock.patch.object(Path, "replace", fail_second), self.assertRaises(OSError):
                vita.install({"save1.txt": "new1", "save2.txt": "new2"}, p, True)
            self.assertEqual((p / "save1.txt").read_text(), "old1")
            self.assertEqual((p / "save2.txt").read_text(), "old2")

    def test_failed_restoration_keeps_the_rest_and_the_pending_marker(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            for name in ("save1.txt", "save2.txt", "save3.txt"):
                (p / name).write_text("old" + name[4])
            original = Path.replace
            def fail(source, target):
                if source.name == "save3.txt" or source.name == "save1.txt.restore":
                    raise OSError("simulated failure")
                return original(source, target)
            with mock.patch.object(Path, "replace", fail), mock.patch("sys.stderr"), self.assertRaises(OSError):
                vita.install({"save1.txt": "new1", "save2.txt": "new2", "save3.txt": "new3"}, p, True)
            # (the one that couldn't be put back is left whole; the next still restored; the marker stays)
            self.assertEqual((p / "save1.txt").read_text(), "new1")
            self.assertEqual((p / "save2.txt").read_text(), "old2")
            self.assertEqual((p / "save3.txt").read_text(), "old3")
            self.assertTrue((p / vita.PENDING).exists())
            with self.assertRaises(vita.InvalidSave):  # (the next import refuses until it's looked at)
                vita.install({"save1.txt": "new1"}, p, True)

    def test_pending_marker_is_owned_by_one_import(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            (p / vita.PENDING).write_text("another import's")
            with self.assertRaises(vita.InvalidSave):
                vita.install({"save1.txt": "new"}, p)
            self.assertEqual((p / vita.PENDING).read_text(), "another import's")  # (not taken over, not removed)
            self.assertFalse((p / "save1.txt").exists())

    def test_pending_marker_never_follows_a_link(self):
        with tempfile.TemporaryDirectory() as folder, tempfile.TemporaryDirectory() as elsewhere:
            p, target = Path(folder), Path(elsewhere) / "planted"
            try:
                (p / vita.PENDING).symlink_to(target)  # (dangling)
            except OSError as err:
                if getattr(err, "winerror", None) == 1314:  # (ERROR_PRIVILEGE_NOT_HELD: Windows without Developer Mode)
                    self.skipTest("this Windows account can't make symbolic links")
                raise
            with self.assertRaises(vita.InvalidSave):
                vita.install({"save1.txt": "new"}, p)
            self.assertFalse(target.exists())
            self.assertFalse((p / "save1.txt").exists())

    def test_failed_stage_creation_releases_the_marker(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            with mock.patch.object(vita.tempfile, "mkdtemp", side_effect=OSError("simulated full disk")), \
                    self.assertRaises(OSError):
                vita.install({"save1.txt": "new"}, p)
            self.assertFalse((p / vita.PENDING).exists())
            self.assertFalse((p / "save1.txt").exists())
            vita.install({"save1.txt": "new"}, p)  # (the next one isn't stopped by it)
            self.assertEqual((p / "save1.txt").read_text(), "new")

    def test_stage_cleanup_failure_leaves_the_import_done(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            (p / "save1.txt").write_text("old")
            with mock.patch.object(vita.shutil, "rmtree", side_effect=OSError("simulated busy folder")), \
                    mock.patch("sys.stderr"):
                backup = vita.install({"save1.txt": "new"}, p, True)
            self.assertEqual((p / "save1.txt").read_text(), "new")
            self.assertEqual((backup / "save1.txt").read_text(), "old")
            self.assertFalse((p / vita.PENDING).exists())  # (finished: the next import isn't refused)
            vita.install({"save2.txt": "new2"}, p)
            self.assertEqual((p / "save2.txt").read_text(), "new2")

    def test_marker_removal_failure_after_placement_is_not_a_failed_import(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder).resolve()  # (as install has it: a temp folder below a link too)
            original = Path.unlink
            def stuck(path, *a, **k):
                if path.name == vita.PENDING and path.parent == p:
                    raise PermissionError("simulated")
                return original(path, *a, **k)
            with mock.patch.object(Path, "unlink", stuck), mock.patch("sys.stderr") as err:
                vita.install({"save1.txt": "new"}, p)
            self.assertEqual((p / "save1.txt").read_text(), "new")
            self.assertIn("could not be removed", "".join(str(c) for c in err.write.call_args_list))

    def test_import_lock_held_by_another_stops_the_import(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            (p / "save1.txt").write_text("old")
            lock = vita.take_lock(p)  # (the game's import or recovery, or another run of this tool)
            try:
                with self.assertRaises(vita.InvalidSave):
                    vita.install({"save1.txt": "new"}, p, True)
            finally:
                vita.free_lock(lock)
            self.assertEqual((p / "save1.txt").read_text(), "old")
            self.assertFalse((p / vita.PENDING).exists())
            vita.install({"save1.txt": "new"}, p, True)  # (once it's let go)
            self.assertEqual((p / "save1.txt").read_text(), "new")

    def test_failed_marker_write_leaves_no_marker(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            (p / "save1.txt").write_text("old")
            real = vita.os.fdopen
            def short(fd, *a, **k):
                f = real(fd, *a, **k)
                def write(data):
                    f.raw.write(data[:8])
                    raise OSError("simulated file size limit")
                f.write = write
                return f
            with mock.patch.object(vita.os, "fdopen", short), self.assertRaises(OSError):
                vita.install({"save1.txt": "new"}, p, True)
            self.assertFalse((p / vita.PENDING).exists())
            self.assertEqual((p / "save1.txt").read_text(), "old")
            vita.install({"save1.txt": "new"}, p, True)  # (the next one isn't stopped by it)
            self.assertEqual((p / "save1.txt").read_text(), "new")

    def test_no_hard_links_never_renames_over_a_new_file(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            def appears_then_unsupported(src, dst):  # (another program's file, made after the check)
                Path(dst).write_text("theirs")
                raise PermissionError("hard links not supported")
            with mock.patch.object(vita.os, "link", appears_then_unsupported), self.assertRaises(vita.InvalidSave):
                vita.install({"save1.txt": "new"}, p)
            self.assertEqual((p / "save1.txt").read_text(), "theirs")
            self.assertFalse((p / vita.PENDING).exists())
            (p / "save1.txt").unlink()
            with mock.patch.object(vita.os, "link", side_effect=PermissionError("hard links not supported")):
                vita.install({"save1.txt": "new"}, p)
            self.assertEqual((p / "save1.txt").read_text(), "new")

    def test_no_hard_links_publishes_whole_files_or_none(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            (p / "save1.txt").write_text("old")
            published = []
            real = vita.rename_new
            def whole(src, dst):  # (the live name made only from the complete staged file, never written in place)
                published.append((Path(src).read_text(), Path(dst).exists()))
                real(src, dst)
            with mock.patch.object(vita.os, "link", side_effect=PermissionError("hard links not supported")), \
                    mock.patch.object(vita, "rename_new", whole):
                vita.install({"save1.txt": "new", "save2.txt": "new2"}, p, True)
            self.assertEqual(published, [("new2", False)])
            self.assertEqual((p / "save2.txt").read_text(), "new2")
            # (no rename that never replaces either: the import fails, nothing made under the live name, the rest put back)
            (p / "save2.txt").unlink()
            with mock.patch.object(vita.os, "link", side_effect=PermissionError("hard links not supported")), \
                    mock.patch.object(vita, "rename_new", side_effect=OSError(vita.errno.ENOSYS, "unsupported")), \
                    self.assertRaises(vita.InvalidSave):
                vita.install({"save1.txt": "newer", "save2.txt": "newer2"}, p, True)
            self.assertFalse((p / "save2.txt").exists())
            self.assertEqual((p / "save1.txt").read_text(), "new")
            self.assertFalse((p / vita.PENDING).exists())

    def test_rename_new_never_replaces(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            (p / "a").write_text("a")
            (p / "b").write_text("b")
            with self.assertRaises(FileExistsError):
                vita.rename_new(p / "a", p / "b")
            self.assertEqual(((p / "a").read_text(), (p / "b").read_text()), ("a", "b"))
            vita.rename_new(p / "a", p / "c")
            self.assertEqual((p / "c").read_text(), "a")
            self.assertFalse((p / "a").exists())

    def test_permanent_bonuses_are_not_double_counted(self):
        data = bytearray(0xc24)
        struct.pack_into("<H", data, 0x320 + 0x48, 100)
        struct.pack_into("<i", data, 0x320 + 0xc, 32590)
        for o in (0x16, 0x1c, 0x20, 0x24, 0x28):
            struct.pack_into("<H", data, 0x320 + o, 3279)
        values = list(map(int, vita.records(data, 0x320, 1, False)[0].split()[1:]))
        self.assertEqual(values[1], 100)
        self.assertEqual(values[-6:], [190] + [39] * 5)

    def test_bags_have_different_encodings(self):
        self.assertEqual(vita.bag(struct.pack("<H", 42 | (5 << 9)), 0, 2), {42: 5})
        self.assertEqual(vita.bag(struct.pack("<HH", 500, 7), 0, 4, True), {500: 7})

    def test_play_time_keeps_completed_hours(self):
        data = bytearray(12)
        struct.pack_into("<ii", data, 4, 36, 195165)
        self.assertEqual(vita.play_seconds(data), 36 * 3600 + 195.165)

    def test_gene_uid_is_not_original_overlapping_stock_id(self):
        gene = {"_id": 0, "masterId": 483, "commands": [-1] * 16, "add": [1, 2, 3, 4]}
        a, b = vita.gene_values(gene, 1, False), vita.gene_values(gene, 2, True)
        self.assertEqual(a[-1], 1)
        self.assertEqual(b[-1], 2)
        self.assertNotEqual(a[3], b[3])

    def test_omega_encounter_switch_and_genes_are_scenario_local(self):
        data = bytearray(0x1558)
        for c in range(10):
            struct.pack_into("<H", data, 0x4a4 + c * 0x4c + 0x48, 1)
        data[0x1546:0x154a] = bytes([1, 1, 1, 0])
        data[0x154a:0x1550] = bytes([0, 1, 0, 2, 0, 0])
        f = 0x1004  # scenario 0 knows ability 85; scenario 1 does not
        data[0x24 + f // 8] |= 1 << (f % 8)
        result = vita.omega_saves(data, 0)
        self.assertIn("\nnoencounters 1 0 0 0\n", result["save1.dat"])
        self.assertIn("\nscenario_genes 1\n", result["save1.dat"])
        self.assertIn("items 85=1\n", result["save1.dat"])
        self.assertIn("otherbag 85=1\n", result["save2.dat"])

    def test_cr3_field_mapping_equipment_and_present_gene(self):
        gene = {"_id": 0, "masterId": 483, "exp": 77, "commands": [-1] * 16,
                "add": [1, 2, 3, 4], "tag": "-MNA-VLE"}
        doc = {"flags": [5], "savedata": {"main_parties": [1, 2, 3, 4, 5], "field": {
            "nDungeonNum": 9, "nAreaNum": 1, "nDungeonLevel": 1,
            "vPosition": [1, 2, 3], "qRotation": [0, 0, 0, 1],
            "bChangeCharacterEnable": True, "bTabMenuEnable": True, "bEncountEnable": False}},
            "profile": {"teamLevel": 139}, "items": [{"masterId": 200048, "count": 1, "tag": "-MNA"}],
            "genes": [gene], "geneStocks": [gene], "characters": [], "gold": 123,
            "coin": 2, "GP": 3, "geneStock": 250,
            "presents": [{"masterId": 483, "category": 1, "gene": gene}]}
        text = vita.cr3_save(doc)
        self.assertIn("\narea d0502\n", text)
        self.assertIn("\ncr3armour 1 48\n", text)
        self.assertIn("\ncr3geneof 1 1\n", text)
        self.assertNotIn("\ncr3geneof 2 ", text)  # a VS tag must not equip the main party
        self.assertIn("\ncr3geneuid 2\n", text)
        present = next(s for s in text.splitlines() if s.startswith("cr3present ")).split()
        self.assertEqual(present[5:7], ["483", "77"])

    def ios_export(self, root):
        """the four games' saves as the iOS apps keep them, a folder each; the same ones as a Vita export"""
        def record(size, fields):
            data = bytearray(size)
            struct.pack_into("<H", data, 2, 0x3f6)
            for offset, fmt, value in fields:
                struct.pack_into("<" + fmt, data, offset, value)
            struct.pack_into("<H", data, 0, vita.crc(data))
            return bytes(data)
        cr1 = [(0x320 + c * 0x4c + 0x48, "H", 100) for c in range(8)] + [(0xc14, "B", 1)]
        # (record 2, the scenario in play's Dante - 6 -, starts at 32: 78 is 46 levels' growth)
        omega = [(0x4a4 + c * 0x4c + 0x48, "H", 78 if c == 2 else 1) for c in range(10)] + [(0x1546, "B", 1), (0x4a4 + 2 * 0x4c + 0xc, "i", 480)]
        system = record(0x98, [(0x8c, "i", 1)])
        doc = {"flags": [5], "profile": {"teamLevel": 90}, "items": [], "genes": [], "characters": [], "gold": 1, "coin": 2,
               "GP": 3, "geneStock": 4, "savedata": {"main_parties": [1, 2, 3, 4, 5], "field": {
            "nDungeonNum": 9, "nAreaNum": 1, "nDungeonLevel": 1, "vPosition": [1, 2, 3], "qRotation": [0, 0, 0, 1],
            "bChangeCharacterEnable": True, "bTabMenuEnable": True, "bEncountEnable": False}}}
        files = {("CR1/Documents/data.dat", "PCSG00497/SAVEDATA0001.bin"): record(0xc24, cr1),
                 ("CR1/Documents/cont.dat", "PCSG00497/SAVEDATA0002.bin"): record(0xc24, cr1 + [(4, "i", 40)]),
                 ("Omega/data.dat", "PCSG00499/SAVEDATA0011.bin"): record(0x1558, omega),
                 ("CR2/system.dat", "PCSG00498/SAVEDATA0020.bin"): system,
                 ("CR2/game.dat", "PCSG00498/SAVEDATA0021.bin"): record(0x910, [(0x5f0, "i", 1)])}
        for (ios, export), data in files.items():
            for p in (root / "ios" / ios, root / "vita" / export):
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_bytes(data)
                os.utime(p, (1000000000, 1000000000))
        (root / "ios/CR3").mkdir()
        (root / "ios/CR3/data002.bin").write_bytes(encoded(doc, compressed=False)[4:])
        return root / "ios", root / "vita", doc

    def test_ios_saves_convert_as_the_vitas(self):
        with tempfile.TemporaryDirectory() as folder:
            ios, export, doc = self.ios_export(Path(folder))
            for game in ("cr1", "omega", "cr2"):
                got, want = vita.convert(ios, game)[0], vita.convert(export, game)[0]
                self.assertEqual(json.loads(got.pop("vita-import.json"))["title"], "iOS")
                want.pop("vita-import.json")
                self.assertEqual(got, want, game)
            self.assertIn("play 144000.0\n", vita.convert(ios, "cr1")[0]["resume.dat"])
            dante = next(l for l in vita.convert(ios, "omega")[0]["save1.dat"].splitlines() if l.startswith("party 6 "))
            self.assertEqual(dante.split()[17], "20")
            got = vita.convert(ios, "cr3")[0]
            self.assertEqual(sorted(got), ["ios-slot2.json", "save2.txt", "vita-import.json"])  # (data002.bin: slot 2)
            self.assertEqual(json.loads(got["ios-slot2.json"]), doc)

    def test_ios_saves_of_another_game_or_two_folders_rejected(self):
        with tempfile.TemporaryDirectory() as folder:
            ios, _, _ = self.ios_export(Path(folder))
            for source, game in ((ios / "Omega", "cr1"), (ios / "CR2", "cr3"), (ios / "CR3", "cr2")):
                with self.assertRaises(vita.InvalidSave):
                    vita.convert(source, game)
            (ios / "CR2 older").mkdir()
            (ios / "CR2 older/game.dat").write_bytes((ios / "CR2/game.dat").read_bytes())
            with self.assertRaises(vita.InvalidSave):
                vita.convert(ios, "cr2")


if __name__ == "__main__":
    unittest.main()
