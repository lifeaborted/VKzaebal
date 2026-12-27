from __future__ import annotations
import json
from dataclasses import dataclass, asdict
from typing import List, Optional
from .metrics import SampleSnapshot
from .touch_recorder import TouchEvent


@dataclass
class BenchmarkSummary:
    duration_sec: float = 0.0
    sample_count: int = 0
    avg_cpu_percent: float = 0.0
    peak_cpu_percent: float = 0.0
    start_pss_mb: float = 0.0
    peak_pss_mb: float = 0.0
    native_heap_start_mb: float = 0.0
    native_heap_peak_mb: float = 0.0
    graphics_peak_mb: float = 0.0
    total_rx_mb: float = 0.0
    total_tx_mb: float = 0.0
    avg_rx_kbps: float = 0.0
    peak_rx_kbps: float = 0.0


class Reporter:
    @staticmethod
    def summarize(samples: List[SampleSnapshot]) -> BenchmarkSummary:
        if not samples:
            return BenchmarkSummary()

        duration = samples[-1].elapsed_sec - samples[0].elapsed_sec
        cpu_vals = [s.cpu.cpu_percent for s in samples]
        pss_vals = [s.memory.pss_mb for s in samples]
        heap_vals = [s.memory.native_heap_mb for s in samples]
        gfx_vals = [s.memory.graphics_mb for s in samples]
        rx_rates = [s.rx_rate_kbps for s in samples]

        tot_rx_bytes = sum(s.delta_rx_bytes for s in samples)
        tot_tx_bytes = sum(s.delta_tx_bytes for s in samples)

        return BenchmarkSummary(
            duration_sec=round(duration, 1),
            sample_count=len(samples),
            avg_cpu_percent=round(sum(cpu_vals) / len(cpu_vals), 1) if cpu_vals else 0.0,
            peak_cpu_percent=round(max(cpu_vals), 1) if cpu_vals else 0.0,
            start_pss_mb=pss_vals[0] if pss_vals else 0.0,
            peak_pss_mb=round(max(pss_vals), 2) if pss_vals else 0.0,
            native_heap_start_mb=heap_vals[0] if heap_vals else 0.0,
            native_heap_peak_mb=round(max(heap_vals), 2) if heap_vals else 0.0,
            graphics_peak_mb=round(max(gfx_vals), 2) if gfx_vals else 0.0,
            total_rx_mb=round(tot_rx_bytes / (1024 * 1024), 2),
            total_tx_mb=round(tot_tx_bytes / (1024 * 1024), 2),
            avg_rx_kbps=round((tot_rx_bytes / 1024.0) / max(duration, 0.001), 1) if duration > 0 else 0.0,
            peak_rx_kbps=round(max(rx_rates), 1) if rx_rates else 0.0,
        )

    @classmethod
    def format_markdown(
        cls,
        summary: BenchmarkSummary,
        samples: List[SampleSnapshot],
        touches: Optional[List[TouchEvent]] = None,
        logs: Optional[List[str]] = None,
        device_name: str = "",
    ) -> str:
        md = []
        md.append(f"# Отчет о производительности приложения ({device_name or 'Android'})")
        md.append("")
        md.append("### 1. Сводные показатели")
        md.append(f"- **Длительность замера:** {summary.duration_sec} сек ({summary.sample_count} срезов)")
        md.append(f"- **Нагрузка CPU:** средняя `{summary.avg_cpu_percent}%`, пиковая `{summary.peak_cpu_percent}%`")
        md.append(f"- **RAM (Total PSS):** старт `{summary.start_pss_mb} МБ` $\\rightarrow$ пик `{summary.peak_pss_mb} МБ`")
        md.append(f"- **Native Heap (C++):** старт `{summary.native_heap_start_mb} МБ` $\\rightarrow$ пик `{summary.native_heap_peak_mb} МБ`")
        if summary.graphics_peak_mb > 0:
            md.append(f"- **Graphics VRAM (текстуры QML):** пик `{summary.graphics_peak_mb} МБ`")
        md.append(f"- **Сетевой трафик (Kernel UID):** скачано **`{summary.total_rx_mb} МБ`** (RX), отдано **`{summary.total_tx_mb} МБ`** (TX)")
        md.append(f"- **Скорость сети:** средняя `{summary.avg_rx_kbps} КБ/с`, пиковая `{summary.peak_rx_kbps} КБ/с`")
        md.append("")

        md.append("### 2. Динамика по секундам (Таймлайн)")
        md.append("| Время | Действие | CPU % | PSS (МБ) | Native (МБ) | Поток RX | Всего RX (МБ) |")
        md.append("|---|---|---|---|---|---|---|")

        # Downsample samples if too many for markdown table
        step = max(1, len(samples) // 30)
        cum_rx = 0
        for i, s in enumerate(samples):
            cum_rx += s.delta_rx_bytes
            if i % step == 0 or i == len(samples) - 1:
                action = s.action_tag or "-"
                cum_rx_mb = round(cum_rx / (1024 * 1024), 2)
                md.append(
                    f"| {s.elapsed_sec:5.1f}s | {action} | {s.cpu.cpu_percent:4.1f}% | "
                    f"{s.memory.pss_mb:6.1f}M | {s.memory.native_heap_mb:6.1f}M | "
                    f"{s.rx_rate_kbps:6.1f} КБ/с | {cum_rx_mb:5.2f}M |"
                )

        if touches:
            md.append("")
            md.append("### 3. Зафиксированные нажатия пользователя (Тапы)")
            md.append(f"Всего зафиксировано событий: {len(touches)}")
            for t in touches[:15]:
                md.append(f"- {t}")
            if len(touches) > 15:
                md.append(f"- *... и еще {len(touches) - 15} событий*")

        if logs:
            md.append("")
            md.append("### 4. Ключевые события в логах (Logcat)")
            for l in logs[-15:]:
                md.append(f"> `{l}`")

        return "\n".join(md)
