"""Generate the isolated Step 39.2 Wokwi project after building its firmware."""

import json
from pathlib import Path


def main():
    root = Path(__file__).resolve().parents[1]
    fixture = root / ".pio/step392-fixture"
    manifest = json.loads((root / "flasher_args.json").read_text(encoding="utf-8"))
    manifest["flash_files"] = {
        offset: file.removeprefix(".pio/build/")
        for offset, file in manifest["flash_files"].items()
    }
    required = [*manifest["flash_files"].values(), "esp32dev_wokwi/firmware.elf"]
    for name in required:
        if not (fixture / name).is_file():
            raise SystemExit(f"Build the deterministic Wokwi fixture first. Missing {name}.")

    diagram = json.loads((root / "diagram.json").read_text(encoding="utf-8"))
    diagram["parts"] += [
        {"type": "wokwi-potentiometer", "id": "outdoorLevel",
         "top": 30, "left": 525, "attrs": {"value": "512"}},
        {"type": "wokwi-slide-switch", "id": "outdoorFault",
         "top": 132, "left": 525, "attrs": {"value": "", "bounce": "0"}},
    ]
    labels = (
        ("ambientLabel", "Ambient light", 5, 220),
        ("ambientFaultLabel", "Ambient fault", 104, 220),
        ("presenceLabel", "Presence", 184, 220),
        ("presenceFaultLabel", "Radar fault", 251, 220),
        ("indoorLabel", "Indoor temp", 5, 355),
        ("indoorFaultLabel", "Indoor fault", 104, 355),
        ("outdoorLabel", "Outdoor temp", 5, 510),
        ("outdoorFaultLabel", "Outdoor fault", 104, 510),
    )
    diagram["parts"] += [
        {"type": "wokwi-text", "id": name, "top": top, "left": left, "attrs": {"text": text}}
        for name, text, top, left in labels
    ]
    diagram["connections"] += [
        ["outdoorLevel:SIG", "esp:VN", "green", []],
        ["outdoorLevel:VCC", "esp:3V3", "red", []],
        ["outdoorLevel:GND", "esp:GND.1", "black", []],
        ["outdoorFault:1", "esp:GND.1", "black", []],
        ["outdoorFault:2", "esp:D4", "blue", []],
        ["outdoorFault:3", "esp:3V3", "red", []],
    ]
    config = (root / "wokwi.toml").read_text(encoding="utf-8")
    config = config.replace(".pio/build/esp32dev_wokwi/", "esp32dev_wokwi/")
    config = config.replace("localhost:8180", "localhost:8181")
    (fixture / "wokwi.toml").write_text(config, encoding="utf-8")
    for name, document in (("diagram.json", diagram), ("flasher_args.json", manifest)):
        (fixture / name).write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
