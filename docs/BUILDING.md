# Building

**[README](../README.md)** > **Building** · [Report an issue](../../../issues/new)

Every release ships these artifacts prebuilt; a build is for changing the configs, tracking `main`, or not trusting someone else's binaries. It produces the same files an [install](INSTALL.md) downloads, written to the repository root and stamped with the base config's project version.

## Contents

- [In the dev container](#in-the-dev-container)
- [Without a container](#without-a-container)
- [What a build produces](#what-a-build-produces)
- [Strapping pin warnings](#strapping-pin-warnings)
- [Firmware updates](FW_UPDATE.md)

## In the dev container

The repository ships a [dev container](../.devcontainer) pinned to ESPHome 2026.8.2, the image the Home Assistant add-on is built from. Open the repository in VS Code, choose Reopen in Container, and build from its terminal:

```bash
python3 scripts/build.py shelly-1-gen4
```

ESP-IDF and the toolchain persist in a Docker volume, so only the first build downloads them.

## Without a container

```bash
python3.13 -m venv ~/esphome-venv && source ~/esphome-venv/bin/activate && pip install esphome
python3 scripts/build.py shelly-1-gen4
```

Use Python 3.12 or newer. Current ESPHome requires it, and on an older interpreter pip silently installs a much older ESPHome instead of failing.

A model's build directory under `configs/.esphome/` belongs to whichever environment last built it; delete it before switching between the container and a host venv.

## What a build produces

| Artifact | For |
|---|---|
| `automatous-io-<model>-esphome-vX.Y.Z-ota.zip` | the stock Shelly web UI |
| `automatous-io-<model>-esphome-vX.Y.Z-uart.bin` | esptool over UART |

The raw app image used for an app-only update is retained under
`configs/.esphome/build/<device_name>/build/<device_name>.bin`. Use it only
through the native ESPHome OTA procedure in [Firmware Updates](FW_UPDATE.md);
it is not the stock-installer ZIP or the full-flash UART image.

`--version` overrides the stamped version for test builds. Run `python3 scripts/build.py` with no arguments to list buildable models, then pass one in place of `shelly-1-gen4` above. For local development, use `python3 scripts/build.py <model>`: it stages this checkout's partition and BL0942 components and strips the remote-only external-component declaration from its temporary local config. A direct `esphome compile configs/<model>.yaml` follows the standalone/adopted config path and bypasses the vendored BL0942 implementation; do not use it for Phase 1 development or validation.

Builds are verified with ESPHome 2026.7.2 and 2026.8.2.

## Strapping pin warnings

Builds print strapping pin warnings for whichever strapping pins that model wires to a relay, button, or LED — GPIO4, GPIO5, and GPIO15 on the 1 Gen4, GPIO4 on the 1PM, GPIO4 and GPIO5 on the 1 Mini, the 1PM Mini, the 2PM, and the EM Mini, GPIO4 on the Plug US, plus a USB-Serial-JTAG note for the 1 Mini's and 1PM Mini's switch input and the 2PM's button, all on GPIO12. They are expected; Shelly's hardware dictates those pins.

## Related documentation

- [README](../README.md) — project overview and supported devices
- [Installing](INSTALL.md) — what to do with the artifacts
- [Firmware updates](FW_UPDATE.md) — stock conversion, app-only OTA, and native ESPHome upload
- [The Partition System](PARTITIONS.md) — what makes these builds boot on Gen4 hardware
- [GPIO Map](GPIO.md) — the pin assignments behind the strapping warnings
