from __future__ import annotations
import re
import time
from typing import Tuple, Optional
from .adb_bridge import AdbBridge


class AuthGuardViolation(Exception):
    """Raised when an action attempts to touch prohibited auth/account areas."""
    pass


class Simulator:
    def __init__(self, bridge: AdbBridge, device_serial: str):
        self.bridge = bridge
        self.device_serial = device_serial
        self.width, self.height = self.get_screen_size()

    def get_screen_size(self) -> Tuple[int, int]:
        out = self.bridge.run_shell(self.device_serial, "wm size")
        # Example output: "Physical size: 1080x2400" or "Override size: ..."
        matches = re.findall(r"(\d+)x(\d+)", out)
        if matches:
            w, h = matches[-1]
            return int(w), int(h)
        return 1080, 2400  # Standard fallback

    def assert_safe_coordinates(self, x: int, y: int):
        """
        Enforce strict safety guard:
        Blocks any taps in top-left drawer menu zone (x < 18% width, y < 15% height).
        Blocks taps in the upper left edge where swiping could open the account drawer.
        """
        if x < int(0.18 * self.width) and y < int(0.15 * self.height):
            raise AuthGuardViolation(
                f"Tap at ({x}, {y}) blocked by Auth Guard: Top-left drawer button / Auth area is restricted."
            )

    def tap(self, x: int, y: int, delay_sec: float = 0.5):
        self.assert_safe_coordinates(x, y)
        self.bridge.run_shell(self.device_serial, f"input tap {x} {y}")
        if delay_sec > 0:
            time.sleep(delay_sec)

    def swipe(self, x1: int, y1: int, x2: int, y2: int, duration_ms: int = 300, delay_sec: float = 0.5):
        self.assert_safe_coordinates(x1, y1)
        self.assert_safe_coordinates(x2, y2)
        self.bridge.run_shell(self.device_serial, f"input swipe {x1} {y1} {x2} {y2} {duration_ms}")
        if delay_sec > 0:
            time.sleep(delay_sec)

    def tap_play_pause(self):
        """Taps the Play/Pause button on the bottom mini-player."""
        # Mini player right section (around 84% width, 95% height)
        x = int(0.84 * self.width)
        y = int(0.95 * self.height)
        self.tap(x, y, delay_sec=0.8)

    def tap_next_track(self):
        """Taps the Next Track button on the bottom mini-player."""
        # Mini player rightmost section (around 95% width, 95% height)
        x = int(0.95 * self.width)
        y = int(0.95 * self.height)
        self.tap(x, y, delay_sec=1.0)

    def tap_prev_track(self):
        """Taps the Previous Track button on the bottom mini-player."""
        # Mini player middle-right section (around 73% width, 95% height)
        x = int(0.73 * self.width)
        y = int(0.95 * self.height)
        self.tap(x, y, delay_sec=1.0)

    def tap_track_in_list(self, index: int = 0):
        """Taps a track in the list (index 0 to 4)."""
        idx = max(0, min(index, 6))
        # First track starts around y=24% height, each item is ~60-70dp high (~6-7% height)
        x = int(0.50 * self.width)
        y = int(0.24 * self.height + (idx * 0.08 * self.height))
        self.tap(x, y, delay_sec=1.0)

    def scroll_playlist(self, direction: str = "down"):
        """Scrolls the tracklist up or down."""
        cx = int(0.50 * self.width)
        if direction.lower() == "down":
            y_start = int(0.70 * self.height)
            y_end = int(0.35 * self.height)
        else:
            y_start = int(0.35 * self.height)
            y_end = int(0.70 * self.height)
        self.swipe(cx, y_start, cx, y_end, duration_ms=400, delay_sec=0.8)

    def open_now_playing_sheet(self):
        """Taps mini-player track info area to expand Now Playing sheet."""
        x = int(0.40 * self.width)
        y = int(0.95 * self.height)
        self.tap(x, y, delay_sec=0.8)

    def close_now_playing_sheet(self):
        """Swipes down from top of Now Playing sheet to close it."""
        cx = int(0.50 * self.width)
        self.swipe(cx, int(0.15 * self.height), cx, int(0.85 * self.height), duration_ms=300, delay_sec=0.8)

    def seek_progress(self, ratio: float = 0.5):
        """Seeks audio progress in Now Playing sheet (ratio between 0.1 and 0.9)."""
        r = max(0.1, min(ratio, 0.9))
        x = int(r * self.width)
        # In Now Playing sheet, seek bar is typically around 68-72% height
        y = int(0.70 * self.height)
        self.tap(x, y, delay_sec=0.8)
