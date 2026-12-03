
Import("env")

from pathlib import Path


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

    rebuild_filesystem = (
        not littlefs_image.is_file()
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

    print(
        f"[FILESYSTEM] littlefs.bin: "
        f"{littlefs_image.stat().st_size:,} bytes"
    )

    print("[FILESYSTEM] LittleFS image ready")
    print("========================================")
    print()


# Prevent recursive execution when building LittleFS.

if "buildfs" not in COMMAND_LINE_TARGETS:
    env.AlwaysBuild("buildprog")

    env.AddPostAction(
        "buildprog",
        prepare_filesystem
    )
