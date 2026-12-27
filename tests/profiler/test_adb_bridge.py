import unittest
import sys
import os

# Add root directory to sys.path
sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "../..")))

from scripts.profiler.adb_bridge import AdbBridge


class TestAdbBridge(unittest.TestCase):
    def setUp(self):
        self.bridge = AdbBridge()

    def test_adb_found(self):
        self.assertTrue(os.path.exists(self.bridge.adb_path))
        self.assertTrue(self.bridge.adb_path.endswith("adb.exe"))

    def test_list_devices(self):
        devices = self.bridge.list_devices()
        # Emulator is running in current session
        self.assertGreater(len(devices), 0)
        self.assertTrue(any(d.is_emulator for d in devices))

    def test_select_device_and_app_info(self):
        device = self.bridge.select_device("emulator")
        self.assertTrue(device.is_emulator)
        
        app_info = self.bridge.get_app_info(device.serial, "org.qtproject.example.VKAudioPlayer")
        self.assertEqual(app_info.package, "org.qtproject.example.VKAudioPlayer")
        self.assertIsNotNone(app_info.uid)
        self.assertGreater(app_info.uid, 10000)


if __name__ == "__main__":
    unittest.main()
