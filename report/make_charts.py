#!/usr/bin/env python
"""Parse the sweep logs and draw every chart of the report.

Inputs:  report/mask_sweep.log, report/pipeline_sweep.log
Outputs: report/mask.csv, report/pipeline.csv and report/figures/chart*.{png,pdf}

All figures are print-ready: white background, serif type, no top/right spines,
colour-blind-safe palette, vector PDF next to a 300 dpi PNG.
"""
import csv
import os
import re
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import FixedLocator, FixedFormatter, NullFormatter

HERE = os.path.dirname(os.path.abspath(__file__))
FIG = os.path.join(HERE, "figures")
os.makedirs(FIG, exist_ok=True)

C_CPU = "#D55E00"     # vermillion: the CPU does everything
C_ALL = "#0072B2"     # blue: the whole GPU round trip
C_KERNEL = "#009E73"  # green: the kernel alone
C_EXTRA = "#CC79A7"   # purple: mask expansion
C_UP = "#E69F00"      # orange: upload

plt.rcParams.update({
    "font.family": "DejaVu Serif", "font.size": 10, "axes.labelsize": 11,
    "axes.titlesize": 10.5, "legend.fontsize": 9, "xtick.labelsize": 9,
    "ytick.labelsize": 9, "axes.linewidth": 0.8, "xtick.direction": "out",
    "ytick.direction": "out", "figure.dpi": 120, "savefig.dpi": 300,
    "savefig.bbox": "tight", "axes.grid": True, "grid.linestyle": ":",
    "grid.linewidth": 0.6, "grid.color": "#999999", "grid.alpha": 0.7,
})


def tidy(ax):
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)


def save(fig, name):
    for ext in ("png", "pdf"):
        p = os.path.join(FIG, f"{name}.{ext}")
        fig.savefig(p, facecolor="white")
        print("wrote", p)
    plt.close(fig)


def mln(n):
    return f"{n/1e6:g}"


def parse_mask():
    rows = []
    with open(os.path.join(HERE, "mask_sweep.log"), encoding="utf-8") as f:
        for line in f:
            if line.startswith("MASKBENCH"):
                rows.append(dict(re.findall(r"(\w+)=([\w.]+)", line.strip())))
    cols = ["mode", "cubes", "data", "frames", "mask_ms", "upload_ms", "submit_ms",
            "gpu_ms", "readback_ms", "expand_ms", "total_ms", "visible", "mask_diff",
            "bytes"]
    with open(os.path.join(HERE, "mask.csv"), "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(cols)
        for r in rows:
            w.writerow([r.get(c, "") for c in cols])

    cpu, gpu, arr_cpu, arr_gpu = {}, {}, {}, {}
    for r in rows:
        n = int(r["cubes"])
        if r["data"] == "proc":
            if r["mode"] == "CPU":
                cpu[n] = {"ms": float(r["mask_ms"]), "visible": int(r["visible"])}
            else:
                gpu[n] = {k: float(r[k]) for k in
                          ("gpu_ms", "readback_ms", "expand_ms", "total_ms")}
                gpu[n]["visible"] = int(r["visible"])
                gpu[n]["diff"] = int(r["mask_diff"])
        elif r["mode"] == "CPU":
            arr_cpu[n] = {"ms": float(r["mask_ms"])}
        else:
            arr_gpu[n] = {k: float(r[k]) for k in
                          ("upload_ms", "gpu_ms", "readback_ms", "expand_ms", "total_ms")}
    print("mask: proc", sorted(cpu), "array", sorted(arr_gpu))
    return cpu, gpu, arr_cpu, arr_gpu


def parse_pipeline():
    rows = []
    with open(os.path.join(HERE, "pipeline_sweep.log"), encoding="utf-8") as f:
        for line in f:
            if not line.startswith("BENCH"):
                continue
            kv = dict(re.findall(r"(\w+)=([\w.]+)", line.strip()))
            rows.append({"mode": kv["culling"], "cubes": int(kv["cubes"]),
                         "fps": float(kv["avg_fps"]), "ms": float(kv["avg_ms"]),
                         "visible": int(kv["visible"])})
    with open(os.path.join(HERE, "pipeline.csv"), "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["mode", "cubes", "fps", "ms", "visible"])
        for r in rows:
            w.writerow([r["mode"], r["cubes"], r["fps"], r["ms"], r["visible"]])
    by = {}
    for r in rows:
        by.setdefault(r["mode"], []).append(r)
    for v in by.values():
        v.sort(key=lambda r: r["cubes"])
    print("pipeline:", {k: len(v) for k, v in by.items()})
    return by


def chart_time(cpu, gpu):
    xs = sorted(gpu)
    fig, ax = plt.subplots(figsize=(6.4, 3.9))
    ax.plot(xs, [cpu[c]["ms"] for c in xs], marker="o", ms=4, lw=1.6, color=C_CPU,
            label="CPU: посчитать маску")
    ax.plot(xs, [gpu[c]["total_ms"] for c in xs], marker="s", ms=4, lw=1.6, color=C_ALL,
            label="GPU: посчитать и вернуть в память")
    ax.plot(xs, [gpu[c]["gpu_ms"] for c in xs], marker="^", ms=4, lw=1.6, color=C_KERNEL,
            label="GPU: только сам расчёт")
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlabel("Количество кубов, млн")
    ax.set_ylabel("Время на кадр, мс")
    ax.xaxis.set_major_locator(FixedLocator(xs))
    ax.xaxis.set_major_formatter(FixedFormatter([mln(c) for c in xs]))
    ax.xaxis.set_minor_formatter(NullFormatter())
    ax.legend(frameon=False, loc="upper left")
    tidy(ax)
    save(fig, "chart1_time")


def chart_ns(cpu, gpu):
    xs = sorted(gpu)
    fig, ax = plt.subplots(figsize=(6.4, 3.9))
    ax.plot(xs, [cpu[c]["ms"] * 1e6 / c for c in xs], marker="o", ms=4, lw=1.6,
            color=C_CPU, label="CPU: посчитать маску")
    ax.plot(xs, [gpu[c]["total_ms"] * 1e6 / c for c in xs], marker="s", ms=4, lw=1.6,
            color=C_ALL, label="GPU: посчитать и вернуть в память")
    ax.plot(xs, [gpu[c]["gpu_ms"] * 1e6 / c for c in xs], marker="^", ms=4, lw=1.6,
            color=C_KERNEL, label="GPU: только сам расчёт")
    ax.set_xscale("log")
    ax.set_xlabel("Количество кубов, млн")
    ax.set_ylabel("Время на один куб, нс")
    ax.set_ylim(0, max(cpu[c]["ms"] * 1e6 / c for c in xs) * 1.18)
    ax.xaxis.set_major_locator(FixedLocator(xs))
    ax.xaxis.set_major_formatter(FixedFormatter([mln(c) for c in xs]))
    ax.xaxis.set_minor_formatter(NullFormatter())
    ax.legend(frameon=False, loc="upper left")
    tidy(ax)
    save(fig, "chart2_ns_per_cube")


def chart_breakdown(cpu, gpu):
    """Composition of the GPU round trip. The CPU line is in chart 1 and 2; here
    only the parts, so that the small segments stay visible."""
    xs = sorted(gpu)
    idx = range(len(xs))
    kern = [gpu[c]["gpu_ms"] for c in xs]
    rb = [gpu[c]["readback_ms"] for c in xs]
    ex = [gpu[c]["expand_ms"] for c in xs]
    tot = [gpu[c]["total_ms"] for c in xs]

    fig, ax = plt.subplots(figsize=(6.4, 3.9))
    ax.bar(idx, kern, width=0.6, color=C_KERNEL, label="расчёт на видеокарте")
    ax.bar(idx, rb, width=0.6, bottom=kern, color=C_ALL, label="пересылка маски в память")
    ax.bar(idx, ex, width=0.6, bottom=[a + b for a, b in zip(kern, rb)], color=C_EXTRA,
           label="разбор маски на CPU")
    for i, t in enumerate(tot):
        ax.text(i, t * 1.02 + max(tot) * 0.012, f"{t:.0f}" if t >= 10 else f"{t:.1f}",
                ha="center", fontsize=8)
    ax.set_xticks(list(idx))
    ax.set_xticklabels([mln(c) for c in xs])
    ax.set_xlabel("Количество кубов, млн")
    ax.set_ylabel("Время на кадр, мс")
    ax.set_ylim(0, max(tot) * 1.12)
    ax.legend(frameon=False, loc="upper left")
    tidy(ax)
    save(fig, "chart3_breakdown")


def chart_upload(arr_cpu, arr_gpu):
    xs = sorted(arr_gpu)
    idx = range(len(xs))
    up = [arr_gpu[c]["upload_ms"] for c in xs]
    kern = [arr_gpu[c]["gpu_ms"] for c in xs]
    rb = [arr_gpu[c]["readback_ms"] for c in xs]
    ex = [arr_gpu[c]["expand_ms"] for c in xs]

    fig, ax = plt.subplots(figsize=(6.4, 3.9))
    ax.bar(idx, up, width=0.5, color=C_UP, label="передача кубов на видеокарту")
    ax.bar(idx, kern, width=0.5, bottom=up, color=C_KERNEL, label="расчёт на видеокарте")
    ax.bar(idx, rb, width=0.5, bottom=[a + b for a, b in zip(up, kern)], color=C_ALL,
           label="пересылка маски в память")
    ax.bar(idx, ex, width=0.5, bottom=[a + b + c for a, b, c in zip(up, kern, rb)],
           color=C_EXTRA, label="разбор маски на CPU")
    ax.plot(idx, [arr_cpu[c]["ms"] for c in xs], marker="o", ms=6, lw=1.6, color=C_CPU,
            label="весь расчёт на CPU")
    ax.set_xticks(list(idx))
    ax.set_xticklabels([mln(c) for c in xs])
    ax.set_xlabel("Количество кубов, млн")
    ax.set_ylabel("Время на кадр, мс")
    ax.legend(frameon=False, loc="upper left")
    tidy(ax)
    save(fig, "chart4_upload")


def chart_pipeline(by):
    names = [("CPU", "CPU: проверяет по одному", C_CPU, "o"),
             ("GPU", "видеокарта, ответ не нужен", C_KERNEL, "s"),
             ("MSK", "видеокарта + маска в память", C_ALL, "^")]
    fig, ax = plt.subplots(figsize=(6.4, 3.9))
    for key, label, color, marker in names:
        rows = by.get(key, [])
        if not rows:
            continue
        ax.plot([r["cubes"] for r in rows], [r["ms"] for r in rows], marker=marker, ms=4,
                lw=1.6, color=color, label=label)
    ticks = [100000, 300000, 1000000, 3000000, 5000000, 10000000, 20000000]
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlabel("Количество кубов, млн")
    ax.set_ylabel("Время кадра, мс")
    ax.xaxis.set_major_locator(FixedLocator(ticks))
    ax.xaxis.set_major_formatter(FixedFormatter(["0.1", "0.3", "1", "3", "5", "10", "20"]))
    ax.xaxis.set_minor_formatter(NullFormatter())
    ax.legend(frameon=False, loc="upper left")
    tidy(ax)
    save(fig, "chart5_pipeline")


def main():
    cpu, gpu, arr_cpu, arr_gpu = parse_mask()
    by = parse_pipeline()
    chart_time(cpu, gpu)
    chart_ns(cpu, gpu)
    chart_breakdown(cpu, gpu)
    chart_upload(arr_cpu, arr_gpu)
    chart_pipeline(by)
    return 0


if __name__ == "__main__":
    sys.exit(main())
