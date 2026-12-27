from __future__ import annotations
import os
import re
import shutil
import subprocess
from dataclasses import dataclass
from typing import Optional, List


@dataclass
class DeviceInfo:
    serial: str
    state: str
    is_emulator: bool
    model: str = ""
    product: str = ""
    device: str = ""
    transport_id: str = ""

    def __str__(self) -> str:
        dev_type = "Emulator" if self.is_emulator else "Physical USB"
        return f"[{dev_type}] {self.serial} ({self.model or self.product or 'Unknown'})"


@dataclass
class AppInfo:
    package: str
    uid: Optional[int] = None
    pid: Optional[int] = None
    is_running: bool = False


class AdbBridge:
    def __init__(self, adb_path: Optional[str] = None):
        self.adb_path = adb_path or self.find_adb()

    @staticmethod
    def find_adb() -> str:
        # 1. Check PATH
        which_adb = shutil.which("adb")
        if which_adb and os.path.exists(which_adb):
            return which_adb

        # 2. Check Android SDK paths in Windows AppData
        local_app_data = os.environ.get("LOCALAPPDATA", "")
        candidates = [
            os.path.join(local_app_data, "Android", "Sdk", "platform-tools", "adb.exe"),
            os.path.join(os.environ.get("ANDROID_HOME", ""), "platform-tools", "adb.exe"),
            os.path.join(os.environ.get("ANDROID_SDK_ROOT", ""), "platform-tools", "adb.exe"),
            r"C:\Users\danya\AppData\Local\Android\Sdk\platform-tools\adb.exe",
        ]
        for candidate in candidates:
            if candidate and os.path.exists(candidate):
                return candidate

        raise FileNotFoundError("Could not locate adb.exe. Please ensure Android SDK platform-tools is installed.")

    def run_command(self, args: List[str], timeout_sec: int = 15) -> str:
        cmd = [self.adb_path] + args
        try:
            res = subprocess.run(
                cmd,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
                errors="replace",
                timeout=timeout_sec,
            )
            return res.stdout
        except subprocess.TimeoutExpired:
            raise TimeoutError(f"ADB command timed out: {' '.join(cmd)}")
        except Exception as e:
            raise RuntimeError(f"Failed to run ADB command {' '.join(cmd)}: {e}")

    def run_shell(self, device_serial: str, shell_cmd: str, timeout_sec: int = 15) -> str:
        return self.run_command(["-s", device_serial, "shell", shell_cmd], timeout_sec=timeout_sec)

    def list_devices(self) -> List[DeviceInfo]:
        output = self.run_command(["devices", "-l"])
        devices = []
        for line in output.splitlines():
            line = line.strip()
            if not line or line.startswith("List of devices"):
                continue

            parts = line.split()
            if len(parts) >= 2:
                serial = parts[0]
                state = parts[1]
                if state != "device":
                    continue

                is_emu = serial.startswith("emulator-") or "sdk_gphone" in line
                props = {}
                for token in parts[2:]:
                    if ":" in token:
                        k, v = token.split(":", 1)
                        props[k] = v

                devices.append(
                    DeviceInfo(
                        serial=serial,
                        state=state,
                        is_emulator=is_emu,
                        model=props.get("model", ""),
                        product=props.get("product", ""),
                        device=props.get("device", ""),
                        transport_id=props.get("transport_id", ""),
                    )
                )
        return devices

    def select_device(self, preference: str = "auto") -> DeviceInfo:
        devices = self.list_devices()
        if not devices:
            raise RuntimeError("No connected Android devices found. Make sure an emulator is running or a device is connected via USB with USB Debugging enabled.")

        pref = preference.lower().strip()

        # Specific serial requested
        for dev in devices:
            if dev.serial == pref:
                return dev

        if pref == "emulator":
            for dev in devices:
                if dev.is_emulator:
                    return dev
            raise RuntimeError("No emulator device found. Active devices: " + ", ".join(d.serial for d in devices))

        if pref in ("usb", "physical", "real"):
            for dev in devices:
                if not dev.is_emulator:
                    return dev
            raise RuntimeError("No physical USB device found. Active devices: " + ", ".join(d.serial for d in devices))

        # Auto preference:
        # If single device, pick it
        if len(devices) == 1:
            return devices[0]

        # If both exist, prioritize emulator for tests if auto
        for dev in devices:
            if dev.is_emulator:
                return dev
        return devices[0]

    def get_app_info(self, device_serial: str, package: str = "org.qtproject.example.VKAudioPlayer") -> AppInfo:
        info = AppInfo(package=package)

        # 1. Resolve UID
        pkg_dump = self.run_shell(device_serial, f"dumpsys package {package}")
        uid_match = re.search(r"(?:userId|uid|appId)=(\d+)", pkg_dump)
        if uid_match:
            info.uid = int(uid_match.group(1))

        # 2. Resolve PID
        # Try pidof first
        pidof_out = self.run_shell(device_serial, f"pidof {package}").strip()
        if pidof_out and pidof_out.isdigit():
            info.pid = int(pidof_out)
            info.is_running = True
        else:
            # Fallback to ps -A
            ps_out = self.run_shell(device_serial, "ps -A")
            for line in ps_out.splitlines():
                if package in line:
                    parts = line.split()
                    if len(parts) >= 2 and parts[1].isdigit():
                        info.pid = int(parts[1])
                        info.is_running = True
                        break

        return info

    def launch_app(self, device_serial: str, package: str = "org.qtproject.example.VKAudioPlayer") -> bool:
        out = self.run_shell(device_serial, f"monkey -p {package} -c android.intent.category.LAUNCHER 1")
        return "Events injected: 1" in out

    def force_stop(self, device_serial: str, package: str = "org.qtproject.example.VKAudioPlayer"):
        self.run_shell(device_serial, f"am force-stop {package}")
