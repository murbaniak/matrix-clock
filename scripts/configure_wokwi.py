Import("env")

from pathlib import Path
import os
import sys


project_dir = Path(env.subst("$PROJECT_DIR"))
sys.path.insert(0, str(project_dir / "scripts"))
from wokwi_filesystem import load_package, prepare_image

data_dir = project_dir / "data_wokwi"
sources, files = load_package(data_dir)
env.Replace(PROJECT_DATA_DIR=str(data_dir))


def package_wokwi_image(build_env, image, size, page=256, block=4096, *, force=False):
    package = Path(build_env.PioPlatform().get_package_dir("tool-mklittlefs"))
    tool = package / ("mklittlefs.exe" if os.name == "nt" else "mklittlefs")
    prepare_image(tool, image, sources, files, size, page, block, force=force)


env["WOKWI_FS_PACKAGE"] = package_wokwi_image
