Import("env")

from pathlib import Path
import shutil


def prepare_wokwi(source, target, env):
    print()
    print("========================================")
    print("Preparing Wokwi Flash images")
    print("========================================")

    build_dir = Path(env.subst("$BUILD_DIR"))
    project_dir = Path(env.subst("$PROJECT_DIR"))

    platform = env.PioPlatform()

    framework_package = platform.get_package_dir(
        "framework-arduinoespressif32"
    )

    if not framework_package:
        raise RuntimeError(
            "Arduino ESP32 framework package not found"
        )

    framework_dir = Path(framework_package)

    # --------------------------------------------
    # Prepare OTA initialization image
    # --------------------------------------------

    boot_app0_source = (
        framework_dir
        / "tools"
        / "partitions"
        / "boot_app0.bin"
    )

    boot_app0_target = (
        build_dir / "boot_app0.bin"
    )

    if not boot_app0_source.is_file():
        raise RuntimeError(
            f"Missing file: {boot_app0_source}"
        )

    if (
        not boot_app0_target.exists()
        or boot_app0_source.stat().st_mtime
        > boot_app0_target.stat().st_mtime
    ):
        shutil.copy2(
            boot_app0_source,
            boot_app0_target
        )

        print("[WOKWI] boot_app0.bin copied")
    else:
        print("[WOKWI] boot_app0.bin already available")

    # --------------------------------------------
    # Prepare LittleFS image
    # --------------------------------------------

    data_dir = project_dir / "data"
    data_dir.mkdir(parents=True, exist_ok=True)

    littlefs_image = build_dir / "littlefs.bin"

    if not littlefs_image.is_file():
        print("[WOKWI] Building LittleFS image")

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
        print("[WOKWI] littlefs.bin already available")

    # --------------------------------------------
    # Verify required Flash images
    # --------------------------------------------

    required_files = (
        "bootloader.bin",
        "boot_app0.bin",
        "partitions.bin",
        "firmware.bin",
        "firmware.elf",
        "littlefs.bin"
    )

    for filename in required_files:
        path = build_dir / filename

        if not path.is_file():
            raise RuntimeError(
                f"Missing Wokwi build artifact: {path}"
            )

        print(
            f"[WOKWI] {filename}: "
            f"{path.stat().st_size:,} bytes"
        )

    print("[WOKWI] Flash images ready")
    print("========================================")
    print()


# Do not execute firmware preparation recursively
# when PlatformIO is building the filesystem.

if "buildfs" not in COMMAND_LINE_TARGETS:
    env.AddPostAction(
        "$BUILD_DIR/${PROGNAME}.bin",
        prepare_wokwi
    )
