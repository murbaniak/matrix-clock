Import("env")

from pathlib import Path
import os
import sys

project = Path(env.subst("$PROJECT_DIR"))
sys.path.insert(0, str(project / "scripts"))
from wokwi_filesystem import load_package, prepare_image

sources, files = load_package(project / "data", project / "data_wokwi" / "web", ("provision.html",))


def package_provisioning(build_env, image, size, page=256, block=4096, *, force=False):
    package = Path(build_env.PioPlatform().get_package_dir("tool-mklittlefs"))
    tool = package / ("mklittlefs.exe" if os.name == "nt" else "mklittlefs")
    prepare_image(tool, image, sources, files, size, page, block, force=force)


env["WOKWI_FS_PACKAGE"] = package_provisioning
