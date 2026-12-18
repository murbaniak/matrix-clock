import re
from pathlib import Path

Import("env")

version_file = Path(env.subst("$PROJECT_DIR")) / "VERSION"
try:
    version = version_file.read_text(encoding="ascii").strip()
except (OSError, UnicodeError) as error:
    raise RuntimeError(f"Cannot read firmware version from {version_file}: {error}") from error

if not re.fullmatch(r"[A-Za-z0-9._-]+", version):
    raise RuntimeError(f"{version_file} must contain one non-empty ASCII version token (A-Z, a-z, 0-9, ., _, -)")

env.Append(CPPDEFINES=[("MATRIX_FIRMWARE_VERSION", env.StringifyMacro(version))])
