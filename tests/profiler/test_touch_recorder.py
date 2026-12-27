import unittest
from unittest.mock import MagicMock, patch
import io
import sys
import os

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "../..")))

from scripts.profiler.adb_bridge import AdbBridge
from scripts.profiler.touch_recorder import TouchRecorder, TouchEvent


class TestTouchRecorder(unittest.TestCase):
    @patch("subprocess.Popen")
    def test_start_stop_cleanly(self, mock_popen):
        mock_proc = MagicMock()
        mock_proc.stdout = io.StringIO(
            "/dev/input/event1: EV_ABS       ABS_MT_POSITION_X    000001f4\n"
            "/dev/input/event1: EV_ABS       ABS_MT_POSITION_Y    000003e8\n"
            "/dev/input/event1: EV_KEY       BTN_TOUCH            DOWN\n"
            "/dev/input/event1: EV_KEY       BTN_TOUCH            UP\n"
        )
        mock_proc.poll.return_value = None
        mock_proc.pid = 1234
        mock_popen.return_value = mock_proc

        bridge = MagicMock(spec=AdbBridge)
        bridge.adb_path = "adb"
        recorder = TouchRecorder(bridge, "emulator-5554")
        
        recorder.start()
        recorder.thread.join(timeout=1.0)
        events = recorder.stop()
        self.assertIsInstance(events, list)
        self.assertFalse(recorder.is_recording)
        self.assertEqual(len(events), 2)
        self.assertEqual(events[0].event_type, "DOWN")
        self.assertEqual(events[0].x, 500)
        self.assertEqual(events[0].y, 1000)
        self.assertEqual(events[1].event_type, "UP")


if __name__ == "__main__":
    unittest.main()
