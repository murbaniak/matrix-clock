"""Stage and verify the Wokwi LittleFS package without touching the live image."""

import gzip
import hashlib
import io
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory


ASSETS = ("index.html", "styles.css", "app.js", "provision.html")
GZIP_LEVEL = 6
WEB_ASSET_BUDGET = 32 * 1024
PACKER_ERROR = re.compile(r"\berror\b|file system is full|no more free space", re.I)


def compress(data):
    output = io.BytesIO()
    with gzip.GzipFile(filename="", mode="wb", fileobj=output, mtime=0,
                       compresslevel=GZIP_LEVEL) as writer:
        writer.write(data)
    return output.getvalue()


def load_package(data_dir, web_dir=None, assets=ASSETS):
    web_dir = web_dir or data_dir / "web"
    sources = {f"web/{name}": (web_dir / name).read_bytes() for name in assets}
    if any(not data for data in sources.values()):
        raise RuntimeError("Wokwi web assets must be nonempty")
    files = {"config.json": (data_dir / "config.json").read_bytes()}
    if not files["config.json"]:
        raise RuntimeError("Wokwi configuration must be nonempty")

    for name, data in sources.items():
        encoded = compress(data)
        files[name + ".gz"] = encoded
        print(f"[WOKWI] {name}: {len(data):,} B source -> {len(encoded):,} B gzip")

    source_size = sum(map(len, sources.values()))
    packaged_size = sum(len(files[name + ".gz"]) for name in sources)
    if packaged_size > WEB_ASSET_BUDGET:
        raise RuntimeError(f"Compressed web assets: {packaged_size:,} B exceed {WEB_ASSET_BUDGET:,} B")
    print(f"[WOKWI] Web assets: {source_size:,} B source -> {packaged_size:,} B gzip "
          f"({packaged_size / source_size:.2%}); {WEB_ASSET_BUDGET - packaged_size:,} B "
          f"headroom under {WEB_ASSET_BUDGET:,} B cap")
    return sources, files


def fingerprint(files, geometry, tool):
    digest = hashlib.sha256()
    for name in ("configure_wokwi.py", "prepare_filesystem.py", "prepare_wokwi.py", Path(__file__).name):
        digest.update(hashlib.sha256(Path(__file__).with_name(name).read_bytes()).digest())
    digest.update(hashlib.sha256(tool.read_bytes()).digest())
    digest.update(repr((geometry, GZIP_LEVEL, WEB_ASSET_BUDGET)).encode("ascii"))
    for name, data in sorted(files.items()):
        digest.update(name.encode("utf-8") + b"\0" + hashlib.sha256(data).digest())
    return digest.hexdigest()


def run_packer(tool, cwd, *args):
    result = subprocess.run([str(tool), *args], cwd=cwd, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, errors="replace", check=False)
    if result.returncode or PACKER_ERROR.search(result.stdout):
        raise RuntimeError(f"LittleFS tool failed (exit {result.returncode}):\n{result.stdout.strip()}")


def verify_files(unpacked, files, sources):
    actual = {path.relative_to(unpacked).as_posix() for path in unpacked.rglob("*") if path.is_file()}
    if actual != files.keys():
        raise RuntimeError(f"LittleFS file set mismatch: missing {sorted(files.keys() - actual)}, "
                           f"unexpected {sorted(actual - files.keys())}")
    for name, expected in files.items():
        data = (unpacked / name).read_bytes()
        if len(data) != len(expected) or data != expected:
            raise RuntimeError(f"LittleFS file content mismatch: {name}")
        if name.endswith(".gz") and gzip.decompress(data) != sources[name[:-3]]:
            raise RuntimeError(f"LittleFS gzip source mismatch: {name}")


def prepare_image(tool, image, sources, files, size, page=256, block=4096, *, force=False):
    tool = tool.resolve()
    geometry = (size, page, block)
    identity = fingerprint(files, geometry, tool)
    receipt = image.with_suffix(".verified")
    if not force and image.is_file() and image.stat().st_size == size and receipt.is_file():
        image_hash = hashlib.sha256(image.read_bytes()).hexdigest()
        if receipt.read_bytes() == f"{identity}\n{image_hash}\n".encode("ascii"):
            print("[WOKWI] Verified LittleFS image is up to date")
            return

    image.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="wokwi-fs-", dir=image.parent) as directory:
        work = Path(directory)
        for name, data in files.items():
            staged = work / "staged" / name
            staged.parent.mkdir(parents=True, exist_ok=True)
            staged.write_bytes(data)

        options = ("-s", str(size), "-p", str(page), "-b", str(block))
        run_packer(tool, work, "-c", "staged", *options, "candidate.bin")
        candidate = work / "candidate.bin"
        if not candidate.is_file() or candidate.stat().st_size != size:
            raise RuntimeError(f"LittleFS candidate is missing or does not match partition size ({size} B)")
        (work / "unpacked").mkdir()
        run_packer(tool, work, "-u", "unpacked", *options, "candidate.bin")
        verify_files(work / "unpacked", files, sources)
        image_hash = hashlib.sha256(candidate.read_bytes()).hexdigest()
        (work / "verified").write_bytes(f"{identity}\n{image_hash}\n".encode("ascii"))
        candidate.replace(image)
        (work / "verified").replace(receipt)
    print(f"[WOKWI] Verified and packaged {image} ({size:,} B, SHA-256 {image_hash})")
