from __future__ import annotations
import re
import time
from dataclasses import dataclass, field
from typing import Optional, List, Dict, Any
from .adb_bridge import AdbBridge, DeviceInfo, AppInfo


@dataclass
class MemoryMetrics:
    pss_mb: float = 0.0
    rss_mb: float = 0.0
    native_heap_mb: float = 0.0
    java_heap_mb: float = 0.0
    graphics_mb: float = 0.0


@dataclass
class NetworkCounters:
    rx_bytes: int = 0
    tx_bytes: int = 0
    rx_packets: int = 0
    tx_packets: int = 0

    @property
    def total_bytes(self) -> int:
        return self.rx_bytes + self.tx_bytes

    @property
    def total_mb(self) -> float:
        return self.total_bytes / (1024 * 1024)

    @property
    def rx_mb(self) -> float:
        return self.rx_bytes / (1024 * 1024)

    @property
    def tx_mb(self) -> float:
        return self.tx_bytes / (1024 * 1024)


@dataclass
class CpuMetrics:
    cpu_percent: float = 0.0
    threads_count: int = 0


@dataclass
class SampleSnapshot:
    timestamp: float
    elapsed_sec: float
    cpu: CpuMetrics
    memory: MemoryMetrics
    network: NetworkCounters
    delta_rx_bytes: int = 0
    delta_tx_bytes: int = 0
    rx_rate_kbps: float = 0.0
    tx_rate_kbps: float = 0.0
    action_tag: str = ""


class MetricsCollector:
    def __init__(self, bridge: AdbBridge, device_serial: str, package: str = "org.qtproject.example.VKAudioPlayer"):
        self.bridge = bridge
        self.device_serial = device_serial
        self.package = package
        self.app_info = self.bridge.get_app_info(device_serial, package)
        
        self.start_time: float = time.time()
        self.last_sample_time: float = self.start_time
        self.last_net_counters: Optional[NetworkCounters] = None

    def refresh_app_info(self):
        self.app_info = self.bridge.get_app_info(self.device_serial, self.package)

    def get_memory_metrics(self) -> MemoryMetrics:
        metrics = MemoryMetrics()
        output = self.bridge.run_shell(self.device_serial, f"dumpsys meminfo {self.package}")
        
        # PSS total
        m_pss = re.search(r"TOTAL PSS:\s+(\d+)", output)
        if m_pss:
            metrics.pss_mb = round(int(m_pss.group(1)) / 1024.0, 2)
            
        # RSS total
        m_rss = re.search(r"TOTAL RSS:\s+(\d+)", output)
        if m_rss:
            metrics.rss_mb = round(int(m_rss.group(1)) / 1024.0, 2)
            
        # Native Heap in App Summary or table
        m_native = re.search(r"Native Heap:\s+(\d+)", output)
        if m_native:
            metrics.native_heap_mb = round(int(m_native.group(1)) / 1024.0, 2)
            
        # Java Heap
        m_java = re.search(r"Java Heap:\s+(\d+)", output)
        if m_java:
            metrics.java_heap_mb = round(int(m_java.group(1)) / 1024.0, 2)
            
        # Graphics
        m_gfx = re.search(r"Graphics:\s+(\d+)", output)
        if m_gfx:
            metrics.graphics_mb = round(int(m_gfx.group(1)) / 1024.0, 2)
            
        return metrics

    def get_cpu_metrics(self) -> CpuMetrics:
        metrics = CpuMetrics()
        if not self.app_info.pid:
            self.refresh_app_info()
            
        if not self.app_info.pid:
            return metrics

        # CPU percent via top
        top_out = self.bridge.run_shell(self.device_serial, f"top -b -n 1 -p {self.app_info.pid}")
        for line in top_out.splitlines():
            line = line.strip()
            if str(self.app_info.pid) in line and self.package in line:
                parts = line.split()
                # Find column matching floating point percentage (e.g. 0.0 or 12.5)
                for part in parts:
                    try:
                        val = float(part)
                        if 0.0 <= val <= 800.0:
                            metrics.cpu_percent = val
                            break
                    except ValueError:
                        continue
                break

        # Threads count
        th_out = self.bridge.run_shell(self.device_serial, f"ls -1 /proc/{self.app_info.pid}/task 2>/dev/null | wc -l").strip()
        if th_out.isdigit():
            metrics.threads_count = int(th_out)
            
        return metrics

    def get_network_counters(self) -> NetworkCounters:
        counters = NetworkCounters()
        if not self.app_info.uid:
            self.refresh_app_info()
            
        if not self.app_info.uid:
            return counters

        uid_str = str(self.app_info.uid)
        
        # Method 1: parse dumpsys netstats detail across all ident blocks
        net_out = self.bridge.run_shell(self.device_serial, "dumpsys netstats detail")
        
        found = False
        blocks = net_out.split("ident=")
        for b in blocks:
            if f"uid={uid_str}" in b and "tag=0x0" in b:
                for m in re.finditer(r"rb=(\d+)\s+rp=(\d+)\s+tb=(\d+)\s+tp=(\d+)", b):
                    rb = int(m.group(1))
                    rp = int(m.group(2))
                    tb = int(m.group(3))
                    tp = int(m.group(4))
                    counters.rx_bytes += rb
                    counters.rx_packets += rp
                    counters.tx_bytes += tb
                    counters.tx_packets += tp
                    found = True

        # Fallback Method 2: check /proc/uid_stat/<UID>/ if available
        if not found or counters.rx_bytes == 0:
            rcv_out = self.bridge.run_shell(self.device_serial, f"cat /proc/uid_stat/{uid_str}/tcp_rcv 2>/dev/null").strip()
            snd_out = self.bridge.run_shell(self.device_serial, f"cat /proc/uid_stat/{uid_str}/tcp_snd 2>/dev/null").strip()
            if rcv_out.isdigit() and snd_out.isdigit():
                counters.rx_bytes = int(rcv_out)
                counters.tx_bytes = int(snd_out)

        return counters

    def take_snapshot(self, action_tag: str = "") -> SampleSnapshot:
        now = time.time()
        elapsed = round(now - self.start_time, 2)
        dt = max(now - self.last_sample_time, 0.001)

        cpu = self.get_cpu_metrics()
        mem = self.get_memory_metrics()
        net = self.get_network_counters()

        delta_rx = 0
        delta_tx = 0
        rx_rate_kbps = 0.0
        tx_rate_kbps = 0.0

        if self.last_net_counters is not None:
            if net.rx_bytes >= self.last_net_counters.rx_bytes:
                delta_rx = net.rx_bytes - self.last_net_counters.rx_bytes
            if net.tx_bytes >= self.last_net_counters.tx_bytes:
                delta_tx = net.tx_bytes - self.last_net_counters.tx_bytes
                
            rx_rate_kbps = round((delta_rx / 1024.0) / dt, 2)
            tx_rate_kbps = round((delta_tx / 1024.0) / dt, 2)

        self.last_sample_time = now
        self.last_net_counters = net

        return SampleSnapshot(
            timestamp=now,
            elapsed_sec=elapsed,
            cpu=cpu,
            memory=mem,
            network=net,
            delta_rx_bytes=delta_rx,
            delta_tx_bytes=delta_tx,
            rx_rate_kbps=rx_rate_kbps,
            tx_rate_kbps=tx_rate_kbps,
            action_tag=action_tag,
        )

    def get_recent_logs(self, lines: int = 50, filter_keywords: Optional[List[str]] = None) -> List[str]:
        if not self.app_info.pid:
            self.refresh_app_info()

        cmd = f"logcat -d -v time"
        if self.app_info.pid:
            cmd += f" --pid={self.app_info.pid}"
            
        raw = self.bridge.run_shell(self.device_serial, cmd)
        all_lines = raw.splitlines()
        if filter_keywords:
            all_lines = [l for l in all_lines if any(k.lower() in l.lower() for k in filter_keywords)]
            
        return all_lines[-lines:]
