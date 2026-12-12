"""Exercise the Wokwi pre-build hook and verified image transaction."""

import contextlib
import gzip
import io
from pathlib import Path
import random
import runpy
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
SCRIPTS = ROOT / "scripts"
sys.path.insert(0, str(SCRIPTS))
import wokwi_filesystem as fs


class Environment(dict):
    def __init__(self, project, data_dir=None):
        super().__init__(PROJECT_DATA_DIR=str(data_dir or project / "data"))
        self.project = project

    def subst(self, value):
        return {"$PROJECT_DIR": str(self.project), "$BUILD_DIR": str(self.project / "build"),
                "$PROJECT_DATA_DIR": self["PROJECT_DATA_DIR"], "$PIOENV": "esp32dev"}[value]

    def Replace(self, **values):
        self.update(values)

    def AlwaysBuild(self, _):
        pass

    def AddPostAction(self, _, action):
        self.post_action = action


class WebAssetBudgetTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.data = self.root / "data_wokwi"
        (self.data / "web").mkdir(parents=True)
        (self.data / "config.json").write_bytes(b'{"schemaVersion":18}\r\n')
        for name in fs.ASSETS:
            (self.data / "web" / name).write_bytes((name * 14000).encode())
        self.tool = self.root / "packer.exe"
        self.tool.write_bytes(b"test packer")
        self.image = self.root / "littlefs.bin"

    def run_prebuild(self, project):
        env = Environment(project)
        with contextlib.redirect_stdout(io.StringIO()) as output:
            runpy.run_path(str(SCRIPTS / "configure_wokwi.py"),
                           init_globals={"Import": lambda _: None, "env": env})
        return env, output.getvalue()

    def load_package(self):
        with contextlib.redirect_stdout(io.StringIO()):
            return fs.load_package(self.data)

    def test_checkout_passes_normal_prebuild_hook(self):
        env, report = self.run_prebuild(ROOT)
        self.assertIn("headroom under 32,768 B cap", report)
        self.assertIn(" B source -> ", report)
        self.assertIn("WOKWI_FS_PACKAGE", env)

    def test_prebuild_rejects_over_budget_before_image_replacement(self):
        self.image.write_bytes(b"last accepted")
        (self.data / "web" / "app.js").write_bytes(random.Random(3462).randbytes(40000))
        with self.assertRaisesRegex(RuntimeError, r"Compressed web assets: .* exceed 32,768 B"):
            self.run_prebuild(self.root)
        self.assertEqual(self.image.read_bytes(), b"last accepted")

    def test_only_expected_files_and_deterministic_gzip(self):
        (self.data / "web" / "stale.js.gz").write_bytes(b"stale")
        sources, packed = self.load_package()
        self.assertEqual(self.load_package(), (sources, packed))
        self.assertEqual(set(packed), {"config.json", *(name + ".gz" for name in sources)})
        self.assertEqual(packed["config.json"], (self.data / "config.json").read_bytes())
        for name, data in sources.items():
            blob = packed[name + ".gz"]
            self.assertEqual(blob[3:8], bytes(5))  # No name flag or timestamp.
            self.assertEqual(gzip.decompress(blob), data)
        (self.data / "web" / "app.js").rename(self.data / "web" / "renamed.js")
        with self.assertRaises(FileNotFoundError):
            self.load_package()

    def test_packaging_failure_preserves_previous_image(self):
        sources, files = self.load_package()
        self.image.write_bytes(b"last accepted")
        for case in ("reported error", "missing file", "zero-length file", "corrupt file",
                     "unexpected file", "bad image size", "nonzero exit"):
            with self.subTest(case=case):
                def packer(command, *, cwd, **_):
                    _, action, *args = command
                    self.assertEqual(self.image.read_bytes(), b"last accepted")
                    if action == "-c":
                        staged = cwd / "staged"
                        self.assertEqual({p.relative_to(staged).as_posix(): p.read_bytes()
                                          for p in staged.rglob("*") if p.is_file()}, files)
                        (cwd / args[-1]).write_bytes(bytes(131071 if case == "bad image size" else 131072))
                        if case == "reported error":
                            return subprocess.CompletedProcess([], 0, stdout="lfs_write error(-28): File system is full.")
                        if case == "nonzero exit":
                            return subprocess.CompletedProcess([], 1, stdout="")
                    else:
                        output = cwd / args[0]
                        for name, data in files.items():
                            path = output / name
                            if name == "web/app.js.gz":
                                if case == "missing file":
                                    continue
                                if case == "zero-length file":
                                    data = b""
                                if case == "corrupt file":
                                    data = bytes(len(data))
                            path.parent.mkdir(parents=True, exist_ok=True)
                            path.write_bytes(data)
                        if case == "unexpected file":
                            (output / "extra.txt").touch()
                    return subprocess.CompletedProcess([], 0, stdout="")

                with patch.object(fs.subprocess, "run", side_effect=packer):
                    with self.assertRaises(RuntimeError):
                        fs.prepare_image(self.tool, self.image, sources, files, 131072)
                self.assertEqual(self.image.read_bytes(), b"last accepted")
                self.assertFalse(self.image.with_suffix(".verified").exists())

    def test_image_freshness_tracks_source_recipe_and_image_bytes(self):
        source, files = self.load_package()
        pack_count = 0

        def packer(_, cwd, action, *args):
            nonlocal pack_count
            if action == "-c":
                pack_count += 1
                (cwd / args[-1]).write_bytes(bytes(131072))
            else:
                for name in files:
                    target = cwd / args[0] / name
                    target.parent.mkdir(parents=True, exist_ok=True)
                    target.write_bytes((cwd / "staged" / name).read_bytes())

        def build(**options):
            with contextlib.redirect_stdout(io.StringIO()):
                fs.prepare_image(self.tool, self.image, source, files, 131072, **options)

        with patch.object(fs, "run_packer", side_effect=packer):
            build()
            build()
            self.assertEqual(pack_count, 1)
            (self.data / "web" / "app.js").write_bytes(b"updated source")
            source, files = self.load_package()
            build()
            self.assertEqual(pack_count, 2)
            with patch.object(fs, "GZIP_LEVEL", 5):
                build()
                self.assertEqual(pack_count, 3)
                build(force=True)
                self.assertEqual(pack_count, 4)
                self.image.write_bytes(b"x" * 131072)
                build()
                self.assertEqual(pack_count, 5)

    def test_production_hook_keeps_existing_packaging(self):
        env = Environment(self.root)
        runpy.run_path(str(SCRIPTS / "prepare_filesystem.py"),
                       init_globals={"Import": lambda _: None, "env": env, "COMMAND_LINE_TARGETS": []})
        firmware_dir = self.root / "build"
        firmware_dir.mkdir()
        image = firmware_dir / "littlefs.bin"
        image.write_bytes(bytes(131072))
        (firmware_dir / "partitions.bin").write_bytes(
            bytes.fromhex("aa50018200003d0000000200") + b"spiffs" + bytes(14))
        production_dir = Path(env["PROJECT_DATA_DIR"])
        production_dir.mkdir()
        (production_dir / "config.json").write_bytes(b"production")
        image.touch()
        with contextlib.redirect_stdout(io.StringIO()) as output:
            env.post_action([], [], env)
        self.assertIn("LittleFS image is up to date", output.getvalue())
        self.assertNotIn("WOKWI_FS_PACKAGE", env)


if __name__ == "__main__":
    unittest.main()
