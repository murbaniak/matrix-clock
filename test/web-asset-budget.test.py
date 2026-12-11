"""Verify the Wokwi pre-build web budget against isolated asset fixtures."""
import contextlib
import io
from pathlib import Path
import runpy
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "scripts/configure_wokwi.py"


class WebAssetBudgetTest(unittest.TestCase):
    def configure(self, js_bytes, extra_bytes=0):
        with tempfile.TemporaryDirectory() as directory:
            data = Path(directory) / "data_wokwi"
            web = data / "web"
            web.mkdir(parents=True)
            (data / "config.json").write_bytes(b"x" * 7218)
            for filename, size in (("index.html", 9000), ("styles.css", 11000), ("app.js", js_bytes)):
                (web / filename).write_bytes(b"x" * size)
            if extra_bytes:
                nested = web / "extra"
                nested.mkdir()
                (nested / "asset.txt").write_bytes(b"x" * extra_bytes)

            class Environment:
                def subst(self, _):
                    return directory

                def Replace(self, *, PROJECT_DATA_DIR):
                    if PROJECT_DATA_DIR != str(data):
                        raise AssertionError(PROJECT_DATA_DIR)

            with contextlib.redirect_stdout(io.StringIO()) as output:
                runpy.run_path(str(SCRIPT), init_globals={"Import": lambda _: None, "env": Environment()})
                return output.getvalue()

    def test_exact_cap_passes_when_all_assets_exceed_old_individual_limits(self):
        output = self.configure(53728)
        for line in ("web/index.html: 9,000 B", "web/styles.css: 11,000 B",
                     "web/app.js: 53,728 B", "73,728 / 73,728 B (0 B headroom)"):
            self.assertIn(line, output)

    def test_nested_asset_over_combined_cap_fails(self):
        with self.assertRaisesRegex(RuntimeError, r"73,729 B exceed 73,728 B"):
            self.configure(53728, extra_bytes=1)


if __name__ == "__main__":
    unittest.main()
