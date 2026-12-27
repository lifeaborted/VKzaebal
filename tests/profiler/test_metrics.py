import unittest
import sys
import os

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "../..")))

from scripts.profiler.adb_bridge import AdbBridge
from scripts.profiler.metrics import MetricsCollector


class TestMetricsCollector(unittest.TestCase):
    def setUp(self):
        self.bridge = AdbBridge()
        self.device = self.bridge.select_device("emulator")
        self.collector = MetricsCollector(self.bridge, self.device.serial, "org.qtproject.example.VKAudioPlayer")

    def test_collect_memory(self):
        mem = self.collector.get_memory_metrics()
        self.assertGreater(mem.pss_mb, 0.0)
        self.assertGreater(mem.native_heap_mb, 0.0)
        print(f"[TEST MEMORY] PSS: {mem.pss_mb} MB, Native Heap: {mem.native_heap_mb} MB, RSS: {mem.rss_mb} MB")

    def test_collect_cpu(self):
        cpu = self.collector.get_cpu_metrics()
        self.assertGreaterEqual(cpu.cpu_percent, 0.0)
        self.assertGreater(cpu.threads_count, 0)
        print(f"[TEST CPU] CPU%: {cpu.cpu_percent}%, Threads: {cpu.threads_count}")

    def test_collect_network_and_snapshot(self):
        net = self.collector.get_network_counters()
        self.assertGreaterEqual(net.rx_bytes, 0)
        self.assertGreaterEqual(net.tx_bytes, 0)
        print(f"[TEST NETWORK] RX: {net.rx_bytes} B, TX: {net.tx_bytes} B")

        snapshot = self.collector.take_snapshot(action_tag="test_init")
        self.assertIsNotNone(snapshot.timestamp)
        self.assertEqual(snapshot.action_tag, "test_init")


if __name__ == "__main__":
    unittest.main()
