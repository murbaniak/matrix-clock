"""Verify the Wokwi pre-build web budget for fixtures and checkout assets."""
import contextlib
import io
from pathlib import Path
import runpy
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "scripts/configure_wokwi.py"


class WebAssetBudgetTest(unittest.TestCase):
    def run_prebuild(self, project):
        class Environment:
            def subst(self, _):
                return str(project)

            def Replace(self, *, PROJECT_DATA_DIR):
                if PROJECT_DATA_DIR != str(project / "data_wokwi"):
                    raise AssertionError(PROJECT_DATA_DIR)

        with contextlib.redirect_stdout(io.StringIO()) as output:
            runpy.run_path(str(SCRIPT), init_globals={"Import": lambda _: None, "env": Environment()})
            return output.getvalue()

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

            return self.run_prebuild(Path(directory))

    def test_exact_cap_passes_when_all_assets_exceed_old_individual_limits(self):
        output = self.configure(61920)
        for line in ("web/index.html: 9,000 B", "web/styles.css: 11,000 B",
                     "web/app.js: 61,920 B", "81,920 / 81,920 B (0 B headroom)"):
            self.assertIn(line, output)

    def test_nested_asset_over_combined_cap_fails(self):
        with self.assertRaisesRegex(RuntimeError, r"81,921 B exceed 81,920 B"):
            self.configure(61920, extra_bytes=1)

    def test_checkout_assets_fit_combined_budget(self):
        self.assertIn(" / 81,920 B", self.run_prebuild(SCRIPT.parents[1]))


if __name__ == "__main__":
    unittest.main()
