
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
    data_dir = Path(env.subst("$PROJECT_DATA_DIR"))
    environment = env.subst("$PIOENV")

    config_file = data_dir / "config.json"
    littlefs_image = build_dir / "littlefs.bin"

    print()
    print("========================================")
    print("Preparing LittleFS image")
    print("========================================")
    print(f"[FILESYSTEM] Environment: {environment}")
    print(f"[FILESYSTEM] Source: {data_dir}")

    if not config_file.is_file():
        raise RuntimeError(
            f"Missing configuration: {config_file}"
        )

    partition_size = littlefs_partition_size(build_dir / "partitions.bin")
    if "WOKWI_FS_PACKAGE" in env:
        env["WOKWI_FS_PACKAGE"](env, littlefs_image, partition_size)
        return

    rebuild_filesystem = (
        not littlefs_image.is_file()
        or littlefs_image.stat().st_size != partition_size
        or config_file.stat().st_mtime_ns
        > littlefs_image.stat().st_mtime_ns
    )

    if rebuild_filesystem:
        print("[FILESYSTEM] Building LittleFS image")

        result = env.Execute(
            env.VerboseAction(
                env.subst(
                    '"$PYTHONEXE" -m platformio run '
                    '-e $PIOENV -t buildfs'
                ),
                "Generating LittleFS image"
            )
        )

        if result != 0:
            raise RuntimeError(
                "LittleFS image generation failed"
            )
    else:
        print("[FILESYSTEM] LittleFS image is up to date")

    if not littlefs_image.is_file():
        raise RuntimeError(
            f"Missing filesystem image: {littlefs_image}"
        )

    image_size = littlefs_image.stat().st_size
    if image_size != partition_size:
        raise RuntimeError(
            f"LittleFS image is {image_size} bytes, expected {partition_size}"
        )

    print(
        f"[FILESYSTEM] littlefs.bin: "
        f"{image_size:,} bytes"
    )

    print("[FILESYSTEM] LittleFS image ready")
    print("========================================")
    print()


# Prevent recursive execution when building LittleFS.

if set(COMMAND_LINE_TARGETS) & {"buildfs", "uploadfs", "uploadfsota"} and "WOKWI_FS_PACKAGE" in env:
    def build_verified_filesystem(source, target, env):
        env["WOKWI_FS_PACKAGE"](env, Path(target[0].get_abspath()), int(env["FS_SIZE"]),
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
