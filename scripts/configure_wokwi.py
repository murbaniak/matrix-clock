
Import("env")

from pathlib import Path

project_dir = Path(env.subst("$PROJECT_DIR"))
data_dir = project_dir / "data_wokwi"

if not (data_dir / "config.json").is_file():
    raise RuntimeError(
        f"Missing Wokwi configuration: {data_dir / 'config.json'}"
    )

env.Replace(PROJECT_DATA_DIR=str(data_dir))

print(f"[WOKWI] Filesystem source: {data_dir}")
