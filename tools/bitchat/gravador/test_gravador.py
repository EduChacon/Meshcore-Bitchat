"""Tests of the flasher's logic, without a radio or a window: python3 tools/bitchat/gravador/test_gravador.py.
With --release-dir, also against real files of a release (a folder with SHA256SUMS and some of its files)."""

import argparse
import contextlib
import hashlib
import io
import json
import os
import shutil
import sys
import tempfile
import types
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_release  # noqa: E402
import gravador  # noqa: E402
import gravador_core as core  # noqa: E402
import make_build_json  # noqa: E402

RELEASE_DIR = None


def header(chip):
    """A minimal ESP image header for `chip` (its IMAGE_CHIP_ID)."""
    data = bytearray(24)
    data[0] = 0xE9
    data[12] = chip & 0xFF
    data[13] = chip >> 8
    return bytes(data)


def entry(label, kind, subtype, offset, size):
    return (b"\xaa\x50" + bytes([kind, subtype]) + offset.to_bytes(4, "little") + size.to_bytes(4, "little")
            + label.encode().ljust(16, b"\0") + b"\0" * 4)


def table(*entries, md5=True):
    """A partition table as ESP-IDF writes it at 0x8000: the entries, their MD5 entry, 0xFF up to 0xC00."""
    data = b"".join(entries)
    if md5:
        data += b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(data).digest()
    return data + b"\xff" * (core.PARTITION_TABLE_SIZE - len(data))


NVS = entry("nvs", 1, 0x02, 0x9000, 0x5000)
OTADATA = entry("otadata", 1, 0x00, 0xE000, 0x2000)
APP0 = entry("app0", 0, 0x10, 0x10000, 0x140000)
APP1 = entry("app1", 0, 0x11, 0x150000, 0x140000)
SPIFFS = entry("spiffs", 1, 0x82, 0x290000, 0x160000)
ARDUINO = table(NVS, OTADATA, APP0, APP1, SPIFFS)  # the Arduino default table (T-Deck, Heltec...)


def merged(chip, at=0, partitions=ARDUINO):
    data = bytearray(b"\xff" * 0x9000)
    data[at : at + 24] = header(chip)
    data[0x8000 : 0x8000 + len(partitions)] = partitions
    return bytes(data)


class Files(unittest.TestCase):
    def test_names(self):
        esp = core.Device("Heltec_v3_companion_radio_ble_bitchat", "esp32")
        nrf = core.Device("t1000e_companion_radio_ble_bitchat", "nrf52")
        self.assertEqual(core.file_name(esp, False), "Heltec_v3_companion_radio_ble_bitchat.bin")
        self.assertEqual(core.file_name(esp, True), "Heltec_v3_companion_radio_ble_bitchat-merged.bin")
        self.assertEqual(core.file_name(nrf, True), "t1000e_companion_radio_ble_bitchat.uf2")
        self.assertEqual(esp.label, "Heltec v3")
        self.assertEqual(core.country_zip("v1.18.0-bitchat1.2", "Europa e Reino Unido"),
                         "MeshCore-Bitchat-v1.18.0-bitchat1.2-Europa-e-Reino-Unido.zip")
        self.assertEqual(core.release_url("v1", "a.bin"),
                         "https://github.com/EduChacon/Meshcore-Bitchat/releases/download/v1/a.bin")

    def test_sums(self):
        data = b"firmware"
        sums = core.parse_sums(f"{hashlib.sha256(data).hexdigest()}  a.bin\nnot a line\n")
        self.assertEqual(core.checked("a.bin", data, sums), data)
        with self.assertRaises(core.CheckError):
            core.checked("a.bin", data + b"!", sums)
        with self.assertRaises(core.CheckError):
            core.checked("b.bin", data, sums)

    def test_country_zip(self):
        data = b"merged image"
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w") as archive:
            archive.writestr("Brasil/LEIA-ME.txt", "nota")
            archive.writestr("Brasil/SHA256SUMS", f"{hashlib.sha256(data).hexdigest()}  x-merged.bin\n")
            archive.writestr("Brasil/x-merged.bin", data)
            archive.writestr("Brasil/y-merged.bin", b"not listed")
        self.assertEqual(core.from_country_zip(buffer.getvalue(), "x-merged.bin"), data)
        with self.assertRaises(core.CheckError):
            core.from_country_zip(buffer.getvalue(), "y-merged.bin")
        with self.assertRaises(core.CheckError):
            core.from_country_zip(buffer.getvalue(), "z-merged.bin")

    def test_work_file(self):
        with tempfile.TemporaryDirectory() as home, mock.patch.object(core, "data_folder",
                                                                       lambda *parts: Path(home)):
            first, second = core.work_file(b"one"), core.work_file(b"two", ".bin")
            self.assertNotEqual(first, second)  # a name of its own each time
            self.assertEqual((first.read_bytes(), second.read_bytes()), (b"one", b"two"))
            core.remove_quietly(first)
            core.remove_quietly(first)  # already gone: nothing happens
            self.assertFalse(first.exists())

    def test_data_folder_is_not_documents(self):
        with tempfile.TemporaryDirectory() as home:
            with mock.patch.object(core, "sys", types.SimpleNamespace(platform="win32")), \
                    mock.patch.dict(os.environ, {"LOCALAPPDATA": home}):
                self.assertEqual(core.backup_folder(), Path(home) / "Gravador-Bitchat" / "copias")
            with mock.patch.object(core, "sys", types.SimpleNamespace(platform="darwin")), \
                    mock.patch.object(core.Path, "home", lambda: Path(home)):
                self.assertEqual(core.data_folder("arquivos"),
                                 Path(home) / "Library" / "Application Support" / "Gravador-Bitchat" / "arquivos")
                self.assertTrue(core.data_folder("arquivos").is_dir())


class Images(unittest.TestCase):
    def test_chip_and_kind(self):
        app = header(9) + b"\x00" * 100
        self.assertEqual(core.check_file(app, False), "ESP32-S3")
        self.assertEqual(core.check_file(merged(9), True), "ESP32-S3")
        # the ESP32's bootloader sits at 0x1000 in a complete image
        self.assertEqual(core.check_file(merged(0, 0x1000), True), "ESP32")
        with self.assertRaises(core.CheckError):
            core.check_file(app, True)  # an application image is not a complete one
        with self.assertRaises(core.CheckError):
            core.check_file(merged(9), False)  # nor the reverse
        with self.assertRaises(core.CheckError):
            core.check_file(b"\x00" * 64, False)

    def test_same_chip(self):
        self.assertTrue(core.same_chip("ESP32-S3", "ESP32-S3"))
        self.assertTrue(core.same_chip("ESP32", "ESP32"))
        self.assertFalse(core.same_chip("ESP32", "ESP32-S3"))
        self.assertFalse(core.same_chip("ESP32-S3", "ESP32-C3"))
        self.assertFalse(core.same_chip(None, "ESP32"))


class Partitions(unittest.TestCase):
    def test_parse(self):
        parts = core.parse_partitions(ARDUINO)
        self.assertEqual([p.label for p in parts], ["nvs", "otadata", "app0", "app1", "spiffs"])
        self.assertEqual(parts[2], core.Partition("app0", 0, 0x10, 0x10000, 0x140000))
        # a table without its MD5 entry ends at the first 0xFF entry
        self.assertEqual(len(core.parse_partitions(table(NVS, APP0, md5=False))), 2)
        self.assertEqual(core.parse_partitions(b"\xff" * core.PARTITION_TABLE_SIZE), [])

    def test_damaged_table(self):
        damaged = bytearray(ARDUINO)
        damaged[0x24] ^= 0x01  # one bit of the otadata offset
        with self.assertRaises(core.CheckError):
            core.parse_partitions(bytes(damaged))

    def test_update_blanks_the_slot_record(self):
        otadata = core.update_plan(ARDUINO, 0x100000)
        self.assertEqual((otadata.offset, otadata.size), (0xE000, 0x2000))
        # a factory app at 0x10000 is started by a blank record too
        factory = table(NVS, OTADATA, entry("factory", 0, 0x00, 0x10000, 0x100000))
        self.assertEqual(core.update_plan(factory, 0x1000).offset, 0xE000)

    def test_update_without_slot_record(self):
        self.assertIsNone(core.update_plan(table(NVS, entry("factory", 0, 0x00, 0x10000, 0x100000)), 0x1000))

    def test_update_refused(self):
        cases = {
            "no app slot at 0x10000": table(NVS, OTADATA, entry("app0", 0, 0x10, 0x20000, 0x140000)),
            "app slot too small": table(NVS, OTADATA, entry("app0", 0, 0x10, 0x10000, 0x1000)),
            "ota_1 at 0x10000": table(NVS, OTADATA, entry("app1", 0, 0x11, 0x10000, 0x140000)),
            "a factory app elsewhere": table(NVS, OTADATA, APP0, entry("factory", 0, 0x00, 0x150000, 0x100000)),
            "unusual slot record": table(NVS, entry("otadata", 1, 0x00, 0xE000, 0x1000), APP0),
            "blank flash": b"\xff" * core.PARTITION_TABLE_SIZE,
        }
        for case, partitions in cases.items():
            with self.subTest(case), self.assertRaises(core.CheckError):
                core.update_plan(partitions, 0x2000)


class Commands(unittest.TestCase):
    """Every step stays in the flasher stub: the session (gravador.Radio) resets the radio once, at the end."""

    STAY = ["--port", "COM3", "--baud", "460800", "--after", "no_reset_stub"]

    def test_full_is_one_write(self):
        self.assertEqual(core.write_command("COM3", "m.bin", True),
                         self.STAY + ["write_flash", "--erase-all", "0x0", "m.bin"])

    def test_update_with_slot_record(self):
        otadata = core.Partition("otadata", 1, 0, 0xE000, 0x2000)
        self.assertEqual(core.write_command("COM3", "a.bin", False, otadata, "blank.bin"),
                         self.STAY + ["write_flash", "0xe000", "blank.bin", "0x10000", "a.bin"])

    def test_update_without_slot_record(self):
        self.assertEqual(core.write_command("COM3", "a.bin", False), self.STAY + ["write_flash", "0x10000", "a.bin"])

    def test_reads(self):
        self.assertEqual(core.backup_command("COM3", "copy.bin"), self.STAY + ["read_flash", "0", "ALL", "copy.bin"])
        self.assertEqual(core.table_command("COM3", "t.bin"), self.STAY + ["read_flash", "0x8000", "0xc00", "t.bin"])


class Countries(unittest.TestCase):
    def test_regions_of_the_build(self):
        self.assertEqual(core.regions({"regions": ["Brasil", "EUA"]}), ["Brasil", "EUA"])
        self.assertEqual(core.regions({"version": "v1"}), [])  # a flasher built before build.json had them

    def test_default_country(self):
        self.assertEqual(core.default_country(["Brasil", "EUA"], "pt"), 0)
        self.assertEqual(core.default_country(["EUA", "Brasil"], "pt"), 1)
        self.assertIsNone(core.default_country(["Brasil", "EUA"], "en"))  # not for a window in English
        self.assertIsNone(core.default_country(["EUA"], "pt"))  # not when the release has no Brasil package

    def test_mac_language(self):
        self.assertEqual(core.apple_language('(\n    "pt-BR",\n    "en-US"\n)\n'), "pt")
        self.assertEqual(core.apple_language("(\n    en,\n    pt\n)\n"), "en")
        self.assertIsNone(core.apple_language(""))

    def test_build_json(self):
        data = make_build_json.build()
        self.assertTrue(data["version"].startswith("v1.18.0-bitchat"))
        kinds = {d["env"]: d["kind"] for d in data["devices"]}
        self.assertEqual(kinds["Heltec_v3_companion_radio_ble_bitchat"], "esp32")
        self.assertEqual(kinds["t1000e_companion_radio_ble_bitchat"], "nrf52")
        self.assertEqual(kinds["LilyGo_TDeck_companion_radio_ble_bitchat"], "esp32")
        # the last ESP32 environment, just before the [bitchat_bridge_nrf52] section
        self.assertEqual(kinds["Xiao_S3_WIO_companion_radio_ble_bitchat"], "esp32")
        self.assertEqual(data["regions"], ["Brasil"])  # a release of the main boards packs Brasil only
        everything = make_build_json.build(regions=["rede-propria eua", "brasil,europa"])
        # the titles name the country ZIPs (pack_regions.py), in regions.json's order
        self.assertEqual(everything["regions"], ["Brasil", "EUA", "Europa e Reino Unido", "Rede propria 918 MHz"])
        with self.assertRaises(SystemExit):
            make_build_json.build(regions=["atlantida"])


class FakeEsp:
    """What gravador.Radio uses of an esptool ESPLoader."""

    def __init__(self, chip, radio, stub=False):
        self.CHIP_NAME, self.radio, self.IS_STUB = chip, radio, stub
        self.secure_download_mode = self.stub_is_disabled = False
        self.sync_stub_detected = False

    def run_stub(self):
        self.radio.events.append("run_stub")
        return FakeEsp(self.CHIP_NAME, self.radio, stub=True)

    def hard_reset(self):
        self.radio.events.append("hard_reset")


class FakeRadio:
    """A radio on a USB port, as esptool sees it: its flash (4 MB with the Arduino table), what was asked of it,
    and an esptool module whose main() reads and writes that flash."""

    def __init__(self, chip="ESP32-S3", fail_write=False):
        self.chip, self.fail_write = chip, fail_write
        self.flash = bytearray(b"\xff" * 0x400000)
        self.flash[0x8000 : 0x8000 + len(ARDUINO)] = ARDUINO
        self.flash[0xE000:0xE020] = b"\x02" + b"\0" * 31  # the slot record: started from app1
        self.events, self.commands = [], []
        main = self.main
        self.module = types.SimpleNamespace(main=main, cmds=types.SimpleNamespace(detect_chip=self.detect_chip))

    def open_port(self, name):
        self.events.append(f"open {name}")
        return types.SimpleNamespace(close=lambda: self.events.append("close"))

    def detect_chip(self, port, baud, mode):
        self.events.append(f"detect {mode}")
        return FakeEsp(self.chip, self)

    def main(self, argv, esp=None):
        self.commands.append(argv)
        self.events.append(argv[argv.index("--after") + 2])
        assert esp is not None and esp.IS_STUB and esp.sync_stub_detected, "a step outside the session"
        assert argv[argv.index("--after") + 1] == "no_reset_stub"
        operation = argv[argv.index("--after") + 2]
        rest = argv[argv.index(operation) + 1 :]
        if operation == "read_flash":
            address, size, out = int(rest[0], 0), rest[1], rest[2]
            size = len(self.flash) if size == "ALL" else int(size, 0)
            Path(out).write_bytes(bytes(self.flash[address : address + size]))
        elif operation == "write_flash":
            if self.fail_write:
                raise SystemExit("A fatal error occurred: lost the radio")
            if rest[0] == "--erase-all":
                self.flash[:] = b"\xff" * len(self.flash)
                rest = rest[1:]
            for address, path in zip(rest[::2], rest[1::2]):
                data = Path(path).read_bytes()
                self.flash[int(address, 0) : int(address, 0) + len(data)] = data


class Flow(unittest.TestCase):
    """The worker from file to esptool, with a fake release and a fake radio."""

    ENV = "Heltec_v3_companion_radio_ble_bitchat"
    APP = header(9) + b"\x5a" * 64
    COMPLETE = merged(9)

    def run_flash(self, full, radio=None, country="", backup=True, local=""):
        radio = radio or FakeRadio()
        files = {f"{self.ENV}.bin": self.APP, f"{self.ENV}-merged.bin": self.COMPLETE}
        archive = io.BytesIO()
        with zipfile.ZipFile(archive, "w") as z:
            z.writestr("Brasil/SHA256SUMS", f"{hashlib.sha256(self.COMPLETE).hexdigest()}  {self.ENV}-merged.bin\n")
            z.writestr(f"Brasil/{self.ENV}-merged.bin", self.COMPLETE)
        files[core.country_zip("v9", "Brasil")] = archive.getvalue()
        files["SHA256SUMS"] = "".join(f"{hashlib.sha256(d).hexdigest()}  {n}\n" for n, d in files.items()).encode()
        news = []
        self.home = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.home, True)

        def folders(*parts):
            folder = self.home.joinpath(*parts)
            folder.mkdir(parents=True, exist_ok=True)
            return folder

        job = {"device": core.Device(self.ENV, "esp32"), "version": "v9", "full": full, "country": country,
               "port": "COM3", "backup": backup, "local": local}
        with mock.patch.object(core, "fetch", lambda url, progress=None: files[url.rsplit("/", 1)[1]]), \
                mock.patch.object(core, "data_folder", folders), \
                mock.patch.object(gravador, "open_port", radio.open_port), \
                mock.patch.dict(sys.modules, {"esptool": radio.module, "esptool.cmds": radio.module.cmds}), \
                contextlib.redirect_stdout(io.StringIO()):
            try:
                gravador.flash(job, lambda kind, value: news.append((kind, value)), gravador.TEXT["pt"])
            finally:
                self.radio, self.news = radio, news
        return radio, news

    def staged(self):
        folder = self.home / "arquivos"
        return sorted(folder.iterdir()) if folder.exists() else []

    def assert_one_session(self, radio, steps, restarted=True):
        """Connected once, the stub started once, the steps, then (if asked) one reset and the port closed."""
        expected = ["open COM3", "detect default_reset", "run_stub"] + steps
        self.assertEqual(radio.events, expected + (["hard_reset"] if restarted else []) + ["close"])

    def test_update_with_backup(self):
        radio, news = self.run_flash(False)
        self.assert_one_session(radio, ["read_flash", "write_flash"])
        backup, write = radio.commands
        self.assertEqual(backup[-3:-1], ["0", "ALL"])
        self.assertEqual(write[-4::2], ["0xe000", "0x10000"])  # the slot record blanked, the app at 0x10000
        # the radio's copy keeps what was there (its table at 0x8000) and stays; the staged files are removed
        copy = Path(backup[-1])
        self.assertEqual(copy.read_bytes()[0x8000 : 0x8000 + len(ARDUINO)], ARDUINO)
        self.assertEqual(copy.parent, self.home / "copias")
        self.assertEqual(self.staged(), [])
        self.assertEqual(bytes(radio.flash[0xE000:0x10000]), b"\xff" * 0x2000)
        self.assertEqual(bytes(radio.flash[0x10000 : 0x10000 + len(self.APP)]), self.APP)
        self.assertIn(("done", True), news)

    def test_update_reads_the_table_without_backup(self):
        radio, news = self.run_flash(False, backup=False)
        self.assert_one_session(radio, ["read_flash", "write_flash"])
        self.assertEqual(radio.commands[0][-3:-1], ["0x8000", "0xc00"])
        self.assertEqual(radio.commands[1][-4::2], ["0xe000", "0x10000"])
        self.assertEqual(self.staged(), [])
        self.assertFalse((self.home / "copias").exists())

    def test_update_refused_writes_nothing(self):
        radio = FakeRadio()
        radio.flash[0x8000:0x8C00] = table(NVS, OTADATA, entry("app0", 0, 0x10, 0x20000, 0x140000))
        before = bytes(radio.flash)
        with self.assertRaises(core.CheckError):
            self.run_flash(False, radio)
        # the radio goes back to its own program, untouched
        self.assert_one_session(radio, ["read_flash"])
        self.assertEqual(bytes(radio.flash), before)
        self.assertEqual(self.staged(), [])

    def test_full_from_country_package(self):
        radio, news = self.run_flash(True, country="Brasil")
        self.assert_one_session(radio, ["read_flash", "write_flash"])
        self.assertEqual(radio.commands[1][-4:-1], ["write_flash", "--erase-all", "0x0"])
        self.assertEqual(bytes(radio.flash[: len(self.COMPLETE)]), self.COMPLETE)
        self.assertEqual(bytes(radio.flash[len(self.COMPLETE) :]), b"\xff" * (len(radio.flash) - len(self.COMPLETE)))
        self.assertIn(("done", True), news)

    def test_wrong_chip_writes_nothing(self):
        radio = FakeRadio(chip="ESP32-C3")
        with self.assertRaises(core.CheckError):
            self.run_flash(False, radio)
        self.assert_one_session(radio, [])

    def test_local_file_is_flashed_from_a_copy(self):
        local = Path(tempfile.mkdtemp()) / "mine.bin"
        self.addCleanup(shutil.rmtree, local.parent, True)
        local.write_bytes(self.APP)
        radio, news = self.run_flash(False, backup=False, local=str(local))
        written = radio.commands[-1][-1]
        self.assertNotEqual(Path(written), local)
        self.assertEqual(Path(written).parent, self.home / "arquivos")
        self.assertEqual(bytes(radio.flash[0x10000 : 0x10000 + len(self.APP)]), self.APP)

    def test_file_changed_before_flashing(self):
        stage = core.work_file

        def tampered(data, suffix=".bin"):
            path = stage(data, suffix)
            if data == self.APP:
                path.write_bytes(data[:-1] + b"!")  # another program, swapped in after the check
            return path

        radio = FakeRadio()
        with mock.patch.object(core, "work_file", tampered), self.assertRaises(core.CheckError):
            self.run_flash(False, radio, backup=False)
        self.assertNotIn("write_flash", radio.events)
        self.assertEqual(self.staged(), [])

    def test_halfway(self):
        radio = FakeRadio(fail_write=True)
        with self.assertRaises(gravador.Halfway) as caught:
            self.run_flash(True, radio)
        # no reset after a broken write: the radio is left for the next try
        self.assert_one_session(radio, ["read_flash", "write_flash"], restarted=False)
        copy = caught.exception.backup
        self.assertTrue(Path(copy).exists())
        self.assertIn("lost the radio", str(caught.exception.error))
        text = gravador.halfway_text(gravador.TEXT["pt"], copy)
        self.assertIn("pode não iniciar", text)
        self.assertIn(str(copy), text)
        self.assertNotIn("{", gravador.halfway_text(gravador.TEXT["en"], ""))
        self.assertEqual(self.staged(), [])

    def test_restart_by_hand(self):
        radio = FakeRadio()

        def refuse():
            raise SystemExit("esptool.py can not exit the download mode over USB")

        original = FakeEsp.hard_reset
        with mock.patch.object(FakeEsp, "hard_reset", lambda self: (original(self), refuse())):
            radio, news = self.run_flash(False, radio)
        self.assertIn(("done", False), news)


class ReleaseFiles(unittest.TestCase):
    """check_release.py: a release folder against what the release promises."""

    TARGETS = ["A_bitchat", "N_bitchat"]
    KINDS = {"A_bitchat": "esp32", "N_bitchat": "nrf52"}
    FILES = ["A_bitchat.bin", "A_bitchat-merged.bin", "N_bitchat.uf2", "N_bitchat.zip"]

    def make(self, folder, skip=(), extra=(), country_files=None, sums=True):
        folder = Path(folder)
        for name in self.FILES + ["W-brasil.bin", "W-brasil-merged.bin", "G-Win.zip", "G-Mac.zip"] + list(extra):
            if name not in skip:
                (folder / name).write_bytes(name.encode())
        package = io.BytesIO()
        inside = self.FILES if country_files is None else country_files
        with zipfile.ZipFile(package, "w") as archive:
            archive.writestr("Brasil/SHA256SUMS", "".join(
                f"{hashlib.sha256(n.encode() + b'br').hexdigest()}  {n}\n" for n in self.FILES))
            for name in inside:
                archive.writestr(f"Brasil/{name}", name.encode() + b"br")
        name = core.country_zip("v9", "Brasil")
        if name not in skip:
            (folder / name).write_bytes(package.getvalue())
        if sums:
            (folder / "SHA256SUMS").write_text("".join(
                f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in sorted(folder.iterdir())))
        return folder

    def problems(self, folder, devices=None, optional=()):
        build = {"version": "v9", "regions": ["Brasil"],
                 "devices": devices if devices is not None else [{"env": "A_bitchat", "kind": "esp32"}]}
        return check_release.check(folder, build, self.TARGETS, self.KINDS, ["W-brasil.bin", "W-brasil-merged.bin"],
                                   ["G-Win.zip", "G-Mac.zip"], optional)

    def test_complete(self):
        with tempfile.TemporaryDirectory() as folder:
            self.assertEqual(self.problems(self.make(folder)), [])
            # an optional flasher may be there, listed in SHA256SUMS like the rest
            self.assertEqual(self.problems(self.make(folder, extra=["G-Intel.zip"]), optional=["G-Intel.zip"]), [])

    def test_missing_pieces(self):
        for missing in ("A_bitchat-merged.bin", "N_bitchat.uf2", "W-brasil.bin", "G-Mac.zip",
                        core.country_zip("v9", "Brasil")):
            with self.subTest(missing), tempfile.TemporaryDirectory() as folder:
                self.assertEqual(self.problems(self.make(folder, skip=[missing])), [f"{missing}: missing"])

    def test_country_package_incomplete(self):
        with tempfile.TemporaryDirectory() as folder:
            problems = self.problems(self.make(folder, country_files=self.FILES[:-1]))
        self.assertEqual(problems, [f"{core.country_zip('v9', 'Brasil')}: N_bitchat.zip missing inside"])

    def test_unexpected_and_unsummed(self):
        with tempfile.TemporaryDirectory() as folder:
            self.make(folder)
            (Path(folder) / "stray.bin").write_bytes(b"?")
            self.assertEqual(self.problems(folder), ["stray.bin: not expected in the release",
                                                     "stray.bin: not in SHA256SUMS, or with another sum"])

    def test_flasher_offers_what_was_not_built(self):
        with tempfile.TemporaryDirectory() as folder:
            problems = self.problems(self.make(folder), devices=[{"env": "Z_bitchat", "kind": "esp32"}])
        self.assertEqual(problems, ["Z_bitchat: offered by the flasher but not built"])


class Release(unittest.TestCase):
    """Real files of a release, when a folder of them is given."""

    def setUp(self):
        if not RELEASE_DIR:
            self.skipTest("no --release-dir")

    def test_real_files(self):
        folder = Path(RELEASE_DIR)
        sums = core.parse_sums((folder / "SHA256SUMS").read_text())
        checked = 0
        for path in sorted(folder.glob("*.bin")):
            data = core.checked(path.name, path.read_bytes(), sums)
            full = path.name.endswith("-merged.bin")
            chip = core.check_file(data, full)
            self.assertTrue(chip.startswith("ESP32"), path.name)
            if full:
                # an update of a radio installed from this release is accepted, and blanks its slot record
                app = folder / path.name.replace("-merged.bin", ".bin")
                if app.exists():
                    table_bytes = data[core.PARTITION_TABLE : core.PARTITION_TABLE + core.PARTITION_TABLE_SIZE]
                    otadata = core.update_plan(table_bytes, app.stat().st_size)
                    self.assertTrue(otadata is None or otadata.size == core.OTADATA_SIZE, path.name)
            checked += 1
        self.assertGreater(checked, 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--release-dir")
    args, rest = parser.parse_known_args()
    RELEASE_DIR = args.release_dir
    unittest.main(argv=[sys.argv[0]] + rest)
