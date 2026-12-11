#!/usr/bin/env python3
"""Upload a built ESPHome app image to an already-converted Shelly Gen4 device.

This intentionally uses ESPHome's native OTA protocol and accepts only a raw
application .bin, never the stock-installer ZIP or the merged UART image.
Run it from the pinned ESPHome 2026.8.2 build environment.
"""

from __future__ import annotations

import argparse
import hashlib
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from scripts import build as build_tools  # noqa: E402


def get_device_name(model_yaml: Path, model: str) -> str:
    match = re.search(
        r'^\s*device_name:\s*"?([A-Za-z0-9_-]+)"?', model_yaml.read_text(), re.M
    )
    return match.group(1) if match else model


def default_app_path(model: str) -> Path:
    model_yaml = build_tools.ESPHOME_DIR / f"{model}.yaml"
    if not model_yaml.is_file():
        raise FileNotFoundError(f"No model config found: {model_yaml}")
    device_name = get_device_name(model_yaml, model)
    build_root = build_tools.ESPHOME_DIR / ".esphome" / "build" / device_name
    candidates = (
        build_root / "build" / f"{device_name}.bin",  # ESPHome 2026.4+ ESP-IDF layout
        build_root / ".pioenvs" / device_name / f"{device_name}.bin",
        build_root / ".pioenvs" / device_name / "firmware.bin",
    )
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise FileNotFoundError(
        f"No raw application image found for {model}; build it first with "
        f"python3 scripts/build.py {model}. Checked: " + ", ".join(map(str, candidates))
    )


def validate_app_image(path: Path) -> None:
    if path.suffix.lower() != ".bin" or "uart" in path.name.lower():
        raise ValueError("Native OTA needs the raw app .bin, not an OTA ZIP or *-uart.bin")
    if not path.is_file() or path.stat().st_size == 0:
        raise ValueError(f"App image is missing or empty: {path}")


def render_upload_config(model: str, staged_model: Path, version: str) -> str:
    hardware = build_tools.load_zipper().HARDWARE[model]
    csv = hardware.get("partitions", "shelly-gen4-stock.csv")
    return build_tools.INSTALLER_TEMPLATE.format(
        model_config=staged_model.stem,
        version=version,
        partitions=build_tools.PARTITIONS.format(csv=csv),
    )


def build_upload_command(esphome: str, device: str, app: Path, config: Path) -> list[str]:
    return [
        esphome,
        "upload",
        "--device",
        device,
        "--ota-platform",
        "esphome",
        "--file",
        str(app.resolve()),
        config.name,
    ]


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def main(argv: list[str] | None = None) -> int:
    zipper = build_tools.load_zipper()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("model", choices=sorted(zipper.HARDWARE))
    parser.add_argument("--device", required=True, help="device IP address or hostname")
    parser.add_argument("--file", type=Path, help="raw app .bin (default: this model's latest build)")
    parser.add_argument("--version", default=None, help="project version used for the upload config")
    parser.add_argument("--yes", action="store_true", help="skip the interactive confirmation")
    parser.add_argument("--dry-run", action="store_true", help="show the native OTA command without connecting")
    args = parser.parse_args(argv)

    model_yaml = build_tools.ESPHOME_DIR / f"{args.model}.yaml"
    if not model_yaml.is_file():
        parser.error(f"no model config found: {model_yaml}")
    try:
        app = (args.file or default_app_path(args.model)).expanduser().resolve()
        validate_app_image(app)
    except (FileNotFoundError, ValueError) as error:
        parser.error(str(error))

    version = args.version or build_tools.base_version()
    size = app.stat().st_size
    print(f"Model: {args.model}\nDevice: {args.device}\nApp: {app}\nSize: {size} bytes\nSHA-256: {sha256(app)}")
    print("Transport: native ESPHome OTA (OTA v2); app partition only; no bootloader/partition-table upload")

    esphome = shutil.which("esphome")
    if not args.dry_run and esphome is None:
        parser.error("esphome CLI not found; run inside the pinned ESPHome dev container")
    esphome = esphome or "esphome"
    temporary_paths = [
        build_tools.ESPHOME_DIR / f".local-{args.model}.yaml",
        build_tools.ESPHOME_DIR / f".local-base-{args.model}.yaml",
        build_tools.ESPHOME_DIR / f".upload-{args.model}.yaml",
    ]
    if any(path.exists() for path in temporary_paths):
        parser.error("upload staging file already exists; inspect/remove stale .local-*/.upload-* files first")

    try:
        staged_model, _ = build_tools.stage_local_build_configs(model_yaml, args.model)
        installer = temporary_paths[-1]
        wrapper = render_upload_config(args.model, staged_model, version)
        if "source: github://automatous-io/" in wrapper:
            parser.error("upload wrapper must use only this checkout's local components")
        installer.write_text(wrapper)
        command = build_upload_command(esphome, args.device, app, installer)
        print("Command: " + shlex.join(command))

        if args.dry_run:
            print("Dry run only: no network connection or device write performed; temporary config is removed.")
            return 0

        if not args.yes:
            if not sys.stdin.isatty():
                parser.error("non-interactive upload requires --yes")
            answer = input(
                f"Confirm {args.device} is a {args.model}, its load is safe to interrupt, "
                "and upload/reboot? [y/N] "
            ).strip().lower()
            if answer not in {"y", "yes"}:
                print("Upload cancelled.")
                return 0

        return subprocess.run(command, cwd=build_tools.ESPHOME_DIR, check=False).returncode
    finally:
        for path in temporary_paths:
            path.unlink(missing_ok=True)


if __name__ == "__main__":
    raise SystemExit(main())
