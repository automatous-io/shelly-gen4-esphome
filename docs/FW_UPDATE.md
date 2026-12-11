# Firmware updates

**[README](../README.md)** > **Firmware updates** · [Report an issue](../../../issues/new)

Choose the update path from the firmware that is **currently running**, not just
from the model number. A stock Shelly installer and an ESPHome application image
are different artifacts and are not interchangeable.

## Choose the correct path

| Device currently running | Artifact and route | What it writes |
| --- | --- | --- |
| Stock Shelly firmware, first conversion | `automatous-io-<model>-esphome-vX.Y.Z-ota.zip` through the stock Shelly web UI; follow the [slot check](INSTALL.md#check-the-running-slot-first) | Stock conversion installer, including its boot/partition work and app image |
| Already converted and running this ESPHome project | Raw ESPHome app `.bin` using `scripts/upload.py` (native ESPHome OTA, OTA v2) | Inactive app slot only; no bootloader or partition-table upload |
| Serial recovery / deliberate full reflash | `automatous-io-<model>-esphome-vX.Y.Z-uart.bin` with the documented esptool procedure | Full merged image; bootloader, partition table, and app |

Do **not** upload the stock-installer ZIP to the local ESPHome `/update` form.
Do **not** use the UART image for a routine OTA update. The stock ZIP's slot
restriction and conversion procedure are documented in [Installing](INSTALL.md)
and [The Partition System](PARTITIONS.md).

## Native ESPHome OTA for an already-converted device

Run these commands in the pinned ESPHome 2026.8.2 dev container described in
[Building](BUILDING.md#in-the-dev-container). Build the target first if its raw
app image is not already present:

```bash
python3 scripts/build.py shelly-plug-us-gen4
python3 scripts/upload.py shelly-plug-us-gen4 --device 192.0.2.10
```

Replace the example address with the device's address. The uploader prints the
model, image size, and SHA-256, then prompts before sending anything. Verify the
device identity and that the attached load can tolerate a reboot; the relay
output may be interrupted. Add `--yes` only when intentionally skipping that
prompt. `--dry-run` stages and prints the native OTA command without connecting
to the device. `--file <path>` selects an alternate raw app `.bin`; `--version`
must match a non-default version used to build that image.

The script reuses the build wrapper and local component staging, so it does not
fetch the repository's remote component source. It invokes the ESPHome CLI with
`--ota-platform esphome` and an explicit `--file`; it does not select the
`web_server` HTTP transport or pass partition-table/bootloader flags. The
corresponding manual CLI form is:

```bash
esphome upload --device <device-address> --ota-platform esphome \
  --file <raw-app.bin> <local-staged-installer-config.yaml>
```

The upload config is generated temporarily by `scripts/upload.py` and removed
afterward. Native ESPHome OTA reports the handshake and final result in the
terminal (for example, `OTA successful` / `Successfully uploaded program`). A
successful upload causes a brief disconnect while the device reboots.

### Verify after upload

1. Wait for the device to return, then reload its local web page. If the page
   looks unchanged, use a cache-bypassing reload or a fresh browser context.
2. For Phase 1 builds, confirm `BL0942 Measurement Valid` is `ON`,
   `BL0942 Requests` and `BL0942 Valid Packets` are increasing together, and
   checksum/header/timeout counters remain zero.
3. Check `BL0942 Time Since Valid Measurement` is recent. A not-yet-available
   packet-rate statistic immediately after boot is not by itself a failure.
4. `Apparent Power`, `Nonactive Power`, `Power Factor`, or the experimental fast
   current ratio may show `NA` when the relevant signal is invalid or the BL0942
   anti-creep status is active. Check raw/status diagnostics before interpreting
   that as an OTA problem.

## Browser `/update` behavior

The local ESPHome web page's OTA form posts a multipart raw app image to
`/update`. In the pinned ESPHome handler, successful OTA schedules a reboot
about 100 ms later and closes the HTTP connection. Consequently, a browser
navigation error at `/update` can be caused by the reboot and is **not** proof
of either success or failure. Verify the ESPHome uploader result and the
rebooted device's entities. The native CLI is preferred when the browser form
does not give a clear result because it reports the OTA handshake and final
status directly.

## Hardware observations

Two Plug US Gen4 devices were observed with Phase 1 entities in December 2026:

- A unit converted from stock with the OTA ZIP had the expanded entity set and
  39 valid packets from 39 requests, with zero observed checksum, header,
  timeout, discarded-byte, or inconsistency events.
- A unit already running ESPHome was first observed on the old entity set after
  a browser `/update` attempt. The raw app was then sent using native ESPHome
  OTA: OTA v2 handshake completed, the 1,676,368-byte upload took 6.37 seconds,
  the CLI reported success, and the device went offline and returned. A fresh,
  cache-bypassing page load showed the Phase 1 entity set and 10 valid packets
  from 10 requests with zero observed communication errors.

The first browser attempt's response was not captured, so its exact failure
mode remains unknown. The browser error alone was ambiguous; the old entity set
afterward showed that Phase 1 was not then active. These observations support
the two distinct update paths above; they are not a substitute for calibrated
metrology or full protection testing. No device addresses or identifiers are
recorded here.
