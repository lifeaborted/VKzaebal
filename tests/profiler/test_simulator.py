import unittest
import sys
import os

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "../..")))

from scripts.profiler.adb_bridge import AdbBridge
from scripts.profiler.simulator import Simulator, AuthGuardViolation


class TestSimulator(unittest.TestCase):
    def setUp(self):
        self.bridge = AdbBridge()
        self.device = self.bridge.select_device("emulator")
        self.simulator = Simulator(self.bridge, self.device.serial)

    def test_screen_size_detected(self):
        w, h = self.simulator.width, self.simulator.height
        self.assertGreater(w, 0)
        self.assertGreater(h, 0)
        print(f"[TEST SCREEN] Detected display: {w}x{h}")

    def test_auth_guard_blocks_drawer(self):
        # Coordinates in top-left menu (e.g. 50, 50) MUST be blocked
        with self.assertRaises(AuthGuardViolation):
            self.simulator.tap(50, 50)

    def test_auth_guard_permits_safe_taps(self):
        # Bottom controls (x=500, y=h-100) are permitted
        try:
            self.simulator.assert_safe_coordinates(int(self.simulator.width * 0.5), int(self.simulator.height * 0.95))
        except AuthGuardViolation:
            self.fail("Safe coordinate should not raise AuthGuardViolation")


if __name__ == "__main__":
    unittest.main()
