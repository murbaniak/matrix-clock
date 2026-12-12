
Import("env")

from pathlib import Path
from struct import Struct


def littlefs_partition_size(partitions):
    entry = Struct("<HBBII16sI")
    with partitions.open("rb") as data:
        for raw in iter(lambda: data.read(entry.size), b""):
            if len(raw) != entry.size:
                break
            magic, kind, subtype, _, size, label, _ = entry.unpack(raw)
            if magic != 0x50AA:
                break
            # Arduino LittleFS uses the partition labeled spiffs in min_spiffs.csv.
            if kind == 1 and subtype == 0x82 and label.rstrip(b"\0") == b"spiffs":
                return size

    raise RuntimeError(f"LittleFS partition not found in {partitions}")


def prepare_filesystem(source, target, env):
    build_dir = Path(env.subst("$BUILD_DIR"))
    partition_size = littlefs_partition_size(build_dir / "partitions.bin")
    env["VERIFIED_FS_PACKAGE"](env, build_dir / "littlefs.bin", partition_size)


if set(COMMAND_LINE_TARGETS) & {"buildfs", "uploadfs", "uploadfsota"}:
    def build_verified_filesystem(source, target, env):
        env["VERIFIED_FS_PACKAGE"](env, Path(target[0].get_abspath()), int(env["FS_SIZE"]),
                                int(env["FS_PAGE"]), int(env["FS_BLOCK"]), force=True)

    if "nobuild" not in COMMAND_LINE_TARGETS:
        image = env.File(env.subst("$BUILD_DIR/${ESP32_FS_IMAGE_NAME}.bin"))
        env.Precious(image)
        image.get_executor().set_action_list(
            env.VerboseAction(build_verified_filesystem, "Building verified LittleFS image")
        )
else:
    env.AlwaysBuild("buildprog")

    env.AddPostAction(
        "buildprog",
        prepare_filesystem
    )
