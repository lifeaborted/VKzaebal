from __future__ import annotations
import sys
import json
from typing import Optional, Dict, Any

from .adb_bridge import AdbBridge
from .metrics import MetricsCollector
from .simulator import Simulator
from .reporter import Reporter


def get_bridge() -> AdbBridge:
    return AdbBridge()


def handle_request(req: Dict[str, Any]) -> Dict[str, Any]:
    cmd = req.get("command", "")
    device_pref = req.get("device", "auto")
    package = req.get("package", "org.qtproject.example.VKAudioPlayer")

    bridge = get_bridge()

    if cmd == "devices":
        devs = bridge.list_devices()
        return {
            "status": "ok",
            "devices": [
                {"serial": d.serial, "is_emulator": d.is_emulator, "model": d.model, "state": d.state}
                for d in devs
            ],
        }

    device = bridge.select_device(device_pref)
    collector = MetricsCollector(bridge, device.serial, package)

    if cmd == "snapshot":
        snap = collector.take_snapshot("mcp_snapshot")
        return {
            "status": "ok",
            "device": str(device),
            "pid": collector.app_info.pid,
            "uid": collector.app_info.uid,
            "cpu_percent": snap.cpu.cpu_percent,
            "threads": snap.cpu.threads_count,
            "pss_mb": snap.memory.pss_mb,
            "native_heap_mb": snap.memory.native_heap_mb,
            "rss_mb": snap.memory.rss_mb,
            "graphics_mb": snap.memory.graphics_mb,
            "rx_bytes": snap.network.rx_bytes,
            "tx_bytes": snap.network.tx_bytes,
            "rx_mb": snap.network.rx_mb,
        }

    elif cmd == "simulate":
        sim = Simulator(bridge, device.serial)
        action = req.get("action", "")
        if action == "play_pause":
            sim.tap_play_pause()
        elif action == "next":
            sim.tap_next_track()
        elif action == "prev":
            sim.tap_prev_track()
        elif action == "seek":
            ratio = float(req.get("ratio", 0.5))
            sim.seek_progress(ratio)
        elif action == "scroll":
            direction = req.get("direction", "down")
            sim.scroll_playlist(direction)
        else:
            return {"status": "error", "error": f"Unknown action: {action}"}
        return {"status": "ok", "action": action, "device": str(device)}

    elif cmd == "logs":
        lines = int(req.get("lines", 50))
        logs = collector.get_recent_logs(lines=lines)
        return {"status": "ok", "lines": logs, "device": str(device)}

    return {"status": "error", "error": f"Unknown command: {cmd}"}


def main():
    if len(sys.argv) > 1:
        # CLI invocation with JSON argument
        try:
            req = json.loads(sys.argv[1])
            res = handle_request(req)
            print(json.dumps(res, ensure_ascii=False, indent=2))
        except Exception as e:
            print(json.dumps({"status": "error", "error": str(e)}))
    else:
        # Line-by-line JSON-RPC loop
        for line in sys.stdin:
            line = line.strip()
            if not line:
                continue
            try:
                req = json.loads(line)
                res = handle_request(req)
                print(json.dumps(res, ensure_ascii=False))
                sys.stdout.flush()
            except Exception as e:
                print(json.dumps({"status": "error", "error": str(e)}))
                sys.stdout.flush()


if __name__ == "__main__":
    main()
