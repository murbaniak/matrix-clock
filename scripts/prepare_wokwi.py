
Import("env")

from pathlib import Path
import shutil


def prepare_wokwi(source, target, env):
    print()
    print("========================================")
    print("Preparing Wokwi Flash images")
    print("========================================")

    build_dir = Path(env.subst("$BUILD_DIR"))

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


if not (set(COMMAND_LINE_TARGETS) & {"buildfs", "uploadfs", "uploadfsota"}):
    env.AddPostAction("buildprog", prepare_wokwi)
