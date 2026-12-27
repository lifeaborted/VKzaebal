from __future__ import annotations
import time
import subprocess
import threading
from dataclasses import dataclass
from typing import List, Optional
from .adb_bridge import AdbBridge


@dataclass
class TouchEvent:
    timestamp: float
    event_type: str  # "DOWN", "UP"
    x: Optional[int] = None
    y: Optional[int] = None

    def __str__(self) -> str:
        coord = f"({self.x}, {self.y})" if self.x is not None and self.y is not None else ""
        return f"[{self.timestamp:.2f}s] Touch {self.event_type} {coord}"


class TouchRecorder:
    def __init__(self, bridge: AdbBridge, device_serial: str):
        self.bridge = bridge
        self.device_serial = device_serial
        self.proc: Optional[subprocess.Popen] = None
        self.thread: Optional[threading.Thread] = None
        self.is_recording = False
        self.events: List[TouchEvent] = []
        self._start_wall_time: float = 0.0

    def start(self):
        self.events.clear()
        self.is_recording = True
        self._start_wall_time = time.time()

        cmd = [self.bridge.adb_path, "-s", self.device_serial, "shell", "getevent", "-lt"]
        self.proc = subprocess.Popen(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            encoding="utf-8",
            errors="replace",
        )

        self.thread = threading.Thread(target=self._read_loop, daemon=True)
        self.thread.start()

    def _read_loop(self):
        cur_x: Optional[int] = None
        cur_y: Optional[int] = None

        if not self.proc or not self.proc.stdout:
            return

        while self.is_recording and self.proc:
            try:
                line = self.proc.stdout.readline()
            except (ValueError, OSError):
                break
            if not line:
                break
            line = line.strip()
            if not line:
                continue

            if "ABS_MT_POSITION_X" in line:
                parts = line.split()
                try:
                    cur_x = int(parts[-1], 16)
                except ValueError:
                    pass
            elif "ABS_MT_POSITION_Y" in line:
                parts = line.split()
                try:
                    cur_y = int(parts[-1], 16)
                except ValueError:
                    pass
            elif "BTN_TOUCH" in line:
                elapsed = time.time() - self._start_wall_time
                if "DOWN" in line:
                    self.events.append(TouchEvent(timestamp=elapsed, event_type="DOWN", x=cur_x, y=cur_y))
                elif "UP" in line:
                    self.events.append(TouchEvent(timestamp=elapsed, event_type="UP", x=cur_x, y=cur_y))
                    cur_x = None
                    cur_y = None

    def stop(self) -> List[TouchEvent]:
        self.is_recording = False
        if self.proc:
            try:
                if self.proc.stdout:
                    self.proc.stdout.close()
            except Exception:
                pass
            try:
                self.proc.kill()
            except Exception:
                pass
            self.proc = None

        return self.events
