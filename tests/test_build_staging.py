import importlib.util
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("shelly_build", ROOT / "scripts" / "build.py")
BUILD = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(BUILD)


class LocalBuildStagingTest(unittest.TestCase):
    def test_local_wrapper_stages_checkout_components_without_original_remote(self):
        model = "phase1-staging-test"
        model_yaml = ROOT / "configs" / "shelly-plug-us-gen4.yaml"
        staged_model, staged_base = BUILD.stage_local_build_configs(model_yaml, model)
        try:
            self.assertNotIn("github://automatous-io/", staged_base.read_text())
            self.assertNotIn("source: github://automatous-io/", staged_model.read_text())
            self.assertIn("shelly_gen4_partition:", staged_base.read_text())
            self.assertIn(f"!include {staged_base.name}", staged_model.read_text())
            self.assertIn("[shelly_gen4_partition, bl0942]", BUILD.INSTALLER_TEMPLATE)
        finally:
            staged_model.unlink(missing_ok=True)
            staged_base.unlink(missing_ok=True)


if __name__ == "__main__":
    unittest.main()
