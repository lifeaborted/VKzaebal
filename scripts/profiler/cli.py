from __future__ import annotations
import sys
import time
import argparse
from typing import List

from .adb_bridge import AdbBridge, DeviceInfo
from .metrics import MetricsCollector, SampleSnapshot
from .simulator import Simulator
from .touch_recorder import TouchRecorder
from .reporter import Reporter

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8")


def cmd_devices(bridge: AdbBridge, args):
    devs = bridge.list_devices()
    if not devs:
        print("[!] Подключенных устройств не найдено. Включите отладку по USB или запустите эмулятор.")
        return
    print(f"[*] Найдено устройств: {len(devs)}")
    for d in devs:
        print(f"  - {d}")


def cmd_snapshot(bridge: AdbBridge, args):
    device = bridge.select_device(args.device)
    collector = MetricsCollector(bridge, device.serial, args.package)
    app = collector.app_info
    
    print(f"[*] Устройство: {device}")
    print(f"[*] Пакет: {app.package} | PID: {app.pid or 'Не запущен'} | UID: {app.uid or 'Unknown'}")
    if not app.pid:
        print("[!] Приложение не запущено на устройстве.")
        return

    snap = collector.take_snapshot("manual_snapshot")
    print("\n--- Мгновенный срез метрик ---")
    print(f"CPU: {snap.cpu.cpu_percent}% (Потоков: {snap.cpu.threads_count})")
    print(f"RAM Total PSS: {snap.memory.pss_mb} МБ (RSS: {snap.memory.rss_mb} МБ)")
    print(f"RAM Native Heap: {snap.memory.native_heap_mb} МБ (C++ буферы / аудиодвижок)")
    print(f"RAM Graphics: {snap.memory.graphics_mb} МБ")
    print(f"Сеть Kernel UID (Всего): RX {snap.network.rx_mb:.2f} МБ | TX {snap.network.tx_mb:.2f} МБ")


def cmd_monitor(bridge: AdbBridge, args):
    device = bridge.select_device(args.device)
    collector = MetricsCollector(bridge, device.serial, args.package)
    app = collector.app_info

    print(f"[*] Старт мониторинга на {device} (длительность: {args.duration}с, шаг: {args.interval}с)...")
    print(f"[*] Пакет: {app.package} (PID: {app.pid}, UID: {app.uid})")
    print("[*] Можете пользоваться плеером на телефоне (нажимать кнопки, переключать треки)...\n")

    recorder = None
    if not device.is_emulator and args.record_touches:
        try:
            recorder = TouchRecorder(bridge, device.serial)
            recorder.start()
            print("[*] Захват тапов с экрана активирован.")
        except Exception as e:
            print(f"[!] Не удалось активировать getevent: {e}")

    samples: List[SampleSnapshot] = []
    end_time = time.time() + args.duration

    # Warmup snapshot
    collector.take_snapshot("start")

    try:
        while time.time() < end_time:
            time.sleep(args.interval)
            snap = collector.take_snapshot()
            samples.append(snap)
            print(
                f"\r[{snap.elapsed_sec:4.1f}s] CPU: {snap.cpu.cpu_percent:4.1f}% | "
                f"RAM PSS: {snap.memory.pss_mb:5.1f}M (Native: {snap.memory.native_heap_mb:5.1f}M) | "
                f"RX Speed: {snap.rx_rate_kbps:6.1f} КБ/с",
                end="",
                flush=True,
            )
    except KeyboardInterrupt:
        print("\n[*] Мониторинг остановлен пользователем.")

    print("\n\n[*] Завершение сессии и сбор итогов...")
    touches = recorder.stop() if recorder else []
    recent_logs = collector.get_recent_logs(lines=20)
    summary = Reporter.summarize(samples)
    report = Reporter.format_markdown(summary, samples, touches, recent_logs, device_name=str(device))

    print("\n" + report)
    if args.output:
        with open(args.output, "w", encoding="utf-8") as f:
            f.write(report)
        print(f"\n[+] Отчет сохранен в: {args.output}")


def cmd_benchmark(bridge: AdbBridge, args):
    device = bridge.select_device(args.device)
    collector = MetricsCollector(bridge, device.serial, args.package)
    simulator = Simulator(bridge, device.serial)

    print(f"[*] Запуск автоматического бенчмарка на {device} ({args.duration}с)...")
    collector.take_snapshot("init")

    samples: List[SampleSnapshot] = []
    end_time = time.time() + args.duration
    step = 0

    while time.time() < end_time:
        action_tag = ""
        # Simulate actions every 6 seconds
        if step == 2:
            action_tag = "SIMULATE: Play/Pause"
            simulator.tap_play_pause()
        elif step == 8:
            action_tag = "SIMULATE: Next Track"
            simulator.tap_next_track()
        elif step == 15:
            action_tag = "SIMULATE: Seek to 50%"
            simulator.seek_progress(0.5)
        elif step == 20:
            action_tag = "SIMULATE: Scroll Tracklist"
            simulator.scroll_playlist("down")

        time.sleep(args.interval)
        step += 1
        snap = collector.take_snapshot(action_tag)
        samples.append(snap)
        print(
            f"\r[{snap.elapsed_sec:4.1f}s] {action_tag or 'Playing...':25} | "
            f"CPU: {snap.cpu.cpu_percent:4.1f}% | PSS: {snap.memory.pss_mb:5.1f}M | "
            f"RX: {snap.rx_rate_kbps:6.1f} КБ/с",
            end="",
            flush=True,
        )

    print("\n\n[*] Бенчмарк завершен.")
    summary = Reporter.summarize(samples)
    logs = collector.get_recent_logs(lines=15)
    report = Reporter.format_markdown(summary, samples, None, logs, device_name=str(device))
    print("\n" + report)


def cmd_logs(bridge: AdbBridge, args):
    device = bridge.select_device(args.device)
    collector = MetricsCollector(bridge, device.serial, args.package)
    logs = collector.get_recent_logs(lines=args.lines, filter_keywords=args.filter)
    print(f"[*] Последние {len(logs)} строк логов {collector.package} на {device}:")
    for l in logs:
        print(l)


def main():
    parser = argparse.ArgumentParser(description="Android Performance Profiler & Tester for VKAudioPlayer")
    parser.add_argument("--device", default="auto", help="Целевое устройство ('auto', 'usb', 'emulator' или серийный номер)")
    parser.add_argument("--package", default="org.qtproject.example.VKAudioPlayer", help="Имя пакета приложения")

    subparsers = parser.add_subparsers(dest="command", required=True)

    # devices
    subparsers.add_parser("devices", help="Список доступных Android устройств")

    # snapshot
    subparsers.add_parser("snapshot", help="Мгновенный срез метрик CPU, RAM и Сети")

    # monitor
    p_mon = subparsers.add_parser("monitor", help="Мониторинг в реальном времени при ручном использовании")
    p_mon.add_argument("--duration", type=int, default=30, help="Длительность мониторинга в секундах")
    p_mon.add_argument("--interval", type=float, default=1.0, help="Интервал замера (секунды)")
    p_mon.add_argument("--record-touches", action="store_true", default=False, help="Записывать тапы через getevent")
    p_mon.add_argument("--output", default="", help="Путь для сохранения отчета Markdown")

    # benchmark
    p_bench = subparsers.add_parser("benchmark", help="Автоматический бенчмарк с симуляцией действий на эмуляторе")
    p_bench.add_argument("--duration", type=int, default=30, help="Длительность теста в секундах")
    p_bench.add_argument("--interval", type=float, default=1.0, help="Интервал сбора метрик")

    # logs
    p_logs = subparsers.add_parser("logs", help="Чтение последних строк logcat")
    p_logs.add_argument("--lines", type=int, default=50, help="Количество строк")
    p_logs.add_argument("--filter", nargs="*", default=None, help="Фильтр по ключевым словам")

    args = parser.parse_args()
    bridge = AdbBridge()

    if args.command == "devices":
        cmd_devices(bridge, args)
    elif args.command == "snapshot":
        cmd_snapshot(bridge, args)
    elif args.command == "monitor":
        cmd_monitor(bridge, args)
    elif args.command == "benchmark":
        cmd_benchmark(bridge, args)
    elif args.command == "logs":
        cmd_logs(bridge, args)


if __name__ == "__main__":
    main()
