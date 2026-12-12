
Import("env")

from pathlib import Path

# Temporary headroom until the Step 34.6 storage capacity evaluation.
WEB_ASSET_BUDGET = 80 * 1024

project_dir = Path(env.subst("$PROJECT_DIR"))
data_dir = project_dir / "data_wokwi"

if not (data_dir / "config.json").is_file():
    raise RuntimeError(
        f"Missing Wokwi configuration: {data_dir / 'config.json'}"
    )

web_dir = data_dir / "web"
for required in ("index.html", "styles.css", "app.js"):
    if not (web_dir / required).is_file():
        raise RuntimeError(f"Missing web asset: {web_dir / required}")

total = 0
for asset in sorted(web_dir.rglob("*")):
    if asset.is_file():
        size = asset.stat().st_size
        total += size
        print(f"[WOKWI] {asset.relative_to(data_dir).as_posix()}: {size:,} B")

if total > WEB_ASSET_BUDGET:
    raise RuntimeError(f"Combined web assets: {total:,} B exceed {WEB_ASSET_BUDGET:,} B")
print(f"[WOKWI] Combined web assets: {total:,} / {WEB_ASSET_BUDGET:,} B "
      f"({WEB_ASSET_BUDGET - total:,} B headroom)")

env.Replace(PROJECT_DATA_DIR=str(data_dir))

print(f"[WOKWI] Filesystem source: {data_dir}")
