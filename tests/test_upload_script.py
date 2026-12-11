#!/usr/bin/env python3
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

from scripts import upload


class NativeUploadScriptTests(unittest.TestCase):
    def test_upload_command_selects_native_ota_and_explicit_raw_file(self):
        command = upload.build_upload_command(
            "esphome",
            "192.0.2.20",
            Path("/tmp/shelly-plug-us-gen4.bin"),
            Path(".upload-shelly-plug-us-gen4.yaml"),
        )
        self.assertEqual(command[1:6], ["upload", "--device", "192.0.2.20", "--ota-platform", "esphome"])
        self.assertIn("--file", command)
        self.assertIn("/tmp/shelly-plug-us-gen4.bin", command)
        self.assertNotIn("--bootloader", command)
        self.assertNotIn("--partition-table", command)

    def test_rejects_stock_zip_and_uart_full_flash_image(self):
        for name in (
            "automatous-io-shelly-plug-us-gen4-esphome-v1.5.2-ota.zip",
            "automatous-io-shelly-plug-us-gen4-esphome-v1.5.2-uart.bin",
        ):
            with self.subTest(name=name), self.assertRaises(ValueError):
                upload.validate_app_image(Path(name))

    def test_accepts_raw_application_binary_name(self):
        with tempfile.TemporaryDirectory() as tmp:
            app = Path(tmp) / "shelly-plug-us-gen4.bin"
            app.write_bytes(b"raw app")
            self.assertIsNone(upload.validate_app_image(app))

    def test_upload_wrapper_uses_local_components_and_stock_partition_reference(self):
        model = "shelly-plug-us-gen4"
        staged = upload.build_tools.ESPHOME_DIR / f".local-{model}.yaml"
        text = upload.render_upload_config(model, staged, upload.build_tools.base_version())
        self.assertIn("components: [shelly_gen4_partition, bl0942]", text)
        self.assertIn("type: local", text)
        self.assertIn("shelly-gen4-stock.csv", text)
        self.assertNotIn("source: github://automatous-io/", text)

    def test_dry_run_stages_local_config_and_never_connects(self):
        with tempfile.TemporaryDirectory() as tmp:
            app = Path(tmp) / "shelly-plug-us-gen4.bin"
            app.write_bytes(b"raw app")
            result = subprocess.run(
                [
                    sys.executable,
                    str(ROOT / "scripts" / "upload.py"),
                    "shelly-plug-us-gen4",
                    "--device",
                    "192.0.2.20",
                    "--file",
                    str(app),
                    "--dry-run",
                ],
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
            )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("--ota-platform esphome", result.stdout)
        self.assertIn("Dry run only", result.stdout)
        for name in (
            ".local-shelly-plug-us-gen4.yaml",
            ".local-base-shelly-plug-us-gen4.yaml",
            ".upload-shelly-plug-us-gen4.yaml",
        ):
            self.assertFalse((ROOT / "configs" / name).exists(), name)


if __name__ == "__main__":
    unittest.main()
