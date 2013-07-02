#!/usr/bin/env python
"""Publication figures (white background, vector output) for the culling report.

Reads report/cull_proc.csv (5M..500M, procedural) and report/bench.csv
(full pipeline, 100k..20M) and writes PNG (300 dpi) + PDF for each figure.
"""
import csv
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import FixedLocator, FixedFormatter, NullFormatter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "figures")
os.makedirs(OUT, exist_ok=True)

C_CPU = "#D55E00"   # vermillion
C_GS = "#0072B2"    # blue
C_KERNEL = "#009E73"  # bluish green
C_GPU2 = "#CC79A7"  # reddish purple

plt.rcParams.update({
    "font.family": "DejaVu Serif",
    "font.size": 10,
    "axes.labelsize": 11,
    "axes.titlesize": 11,
    "legend.fontsize": 9,
    "xtick.labelsize": 9,
    "ytick.labelsize": 9,
    "axes.linewidth": 0.8,
    "xtick.direction": "out",
    "ytick.direction": "out",
    "figure.dpi": 120,
    "savefig.dpi": 300,
    "savefig.bbox": "tight",
    "axes.grid": True,
    "grid.linestyle": ":",
    "grid.linewidth": 0.6,
    "grid.color": "#999999",
    "grid.alpha": 0.7,
})


def tidy(ax):
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)


def save(fig, name):
    for ext in ("png", "pdf"):
        path = os.path.join(OUT, f"{name}.{ext}")
        fig.savefig(path)
        print("wrote", path)
    plt.close(fig)


def load_proc():
    rows = []
    with open(os.path.join(HERE, "cull_proc.csv"), newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            rows.append({
                "mode": r["mode"], "feed": r["feed"], "cubes": int(r["cubes"]),
                "test": float(r["test_ms"]), "submit": float(r["submit_ms"]),
                "gpu": float(r["gpu_ms"]), "readback": float(r["readback_ms"]),
                "total": float(r["total_ms"]), "visible": int(r["visible"]),
            })
    cpu, pts, tri = {}, {}, {}
    for r in rows:
        if r["mode"] == "CPU":
            cpu.setdefault(r["cubes"], r)
        elif r["feed"] == "points":
            pts[r["cubes"]] = r
        else:
            tri[r["cubes"]] = r
    return cpu, pts, tri


def load_pipeline():
    rows = []
    with open(os.path.join(HERE, "bench.csv"), newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            rows.append({"mode": r["mode"], "cubes": int(r["cubes"]),
                         "fps": float(r["fps"]), "ms": float(r["ms"])})
    by = {}
    for r in rows:
        by.setdefault(r["mode"], []).append(r)
    for v in by.values():
        v.sort(key=lambda r: r["cubes"])
    return by


def fig_time(cpu, pts):
    xs = sorted(pts)
    fig, ax = plt.subplots(figsize=(6.4, 3.9))
    ax.plot(xs, [cpu[c]["total"] for c in xs], marker="o", ms=4, lw=1.6, color=C_CPU,
            label="CPU: тест + сборка индексов")
    ax.plot(xs, [pts[c]["total"] for c in xs], marker="s", ms=4, lw=1.6, color=C_GS,
            label="GS: всего (ядро + чтение списка)")
    ax.plot(xs, [pts[c]["gpu"] for c in xs], marker="^", ms=4, lw=1.6, color=C_KERNEL,
            label="GS: только ядро на GPU")
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlabel("Количество кубов, млн")
    ax.set_ylabel("Время отсечения на кадр, мс")
    ax.xaxis.set_major_locator(FixedLocator(xs))
    ax.xaxis.set_major_formatter(FixedFormatter([f"{c//1000000}" for c in xs]))
    ax.xaxis.set_minor_formatter(NullFormatter())
    ax.legend(frameon=False, loc="upper left")
    tidy(ax)
    save(fig, "fig1_cull_time")


def fig_ns(cpu, pts):
    xs = sorted(pts)
    fig, ax = plt.subplots(figsize=(6.4, 3.9))
    ax.plot(xs, [cpu[c]["total"] * 1e6 / c for c in xs], marker="o", ms=4, lw=1.6,
            color=C_CPU, label="CPU: тест + сборка индексов")
    ax.plot(xs, [pts[c]["total"] * 1e6 / c for c in xs], marker="s", ms=4, lw=1.6,
            color=C_GS, label="GS: всего (ядро + чтение списка)")
    ax.plot(xs, [pts[c]["gpu"] * 1e6 / c for c in xs], marker="^", ms=4, lw=1.6,
            color=C_KERNEL, label="GS: только ядро на GPU")
    ax.set_xscale("log")
    ax.set_xlabel("Количество кубов, млн")
    ax.set_ylabel("Время на один куб, нс")
    ax.set_ylim(0, max(cpu[c]["total"] * 1e6 / c for c in xs) * 1.15)
    ax.xaxis.set_major_locator(FixedLocator(xs))
    ax.xaxis.set_major_formatter(FixedFormatter([f"{c//1000000}" for c in xs]))
    ax.xaxis.set_minor_formatter(NullFormatter())
    ax.legend(frameon=False, loc="upper left")
    tidy(ax)
    save(fig, "fig2_ns_per_cube")


def fig_breakdown(cpu, pts):
    xs = sorted(pts)
    labels = [f"{c//1000000}" for c in xs]
    gpu = [pts[c]["gpu"] for c in xs]
    rb = [pts[c]["readback"] for c in xs]
    idx = range(len(xs))

    fig, ax = plt.subplots(figsize=(6.4, 3.9))
    ax.bar(idx, gpu, width=0.55, color=C_KERNEL, label="GS: ядро на GPU")
    ax.bar(idx, rb, width=0.55, bottom=gpu, color=C_GS, label="GS: чтение списка в RAM")
    ax.plot(idx, [cpu[c]["total"] for c in xs], marker="o", ms=4, lw=1.6, color=C_CPU,
            label="CPU: тест + сборка индексов")
    ax.set_xticks(list(idx))
    ax.set_xticklabels(labels)
    ax.set_xlabel("Количество кубов, млн")
    ax.set_ylabel("Время на кадр, мс")
    ax.legend(frameon=False, loc="upper left")
    tidy(ax)
    save(fig, "fig3_gs_breakdown")


def fig_feed(pts, tri):
    xs = sorted(tri)
    fig, ax = plt.subplots(figsize=(6.4, 3.9))
    w = 0.36
    idx = range(len(xs))
    ax.bar([i - w / 2 for i in idx], [pts[c]["gpu"] for c in xs], width=w, color=C_KERNEL,
           label="1 вершина на куб (1 вызов GS)")
    ax.bar([i + w / 2 for i in idx], [tri[c]["gpu"] for c in xs], width=w, color=C_GPU2,
           label="36 вершин на куб (12 вызовов GS)")
    for i, c in enumerate(xs):
        ax.text(i - w / 2, pts[c]["gpu"] + 8, f"{pts[c]['gpu']:.0f}", ha="center", fontsize=8)
        ax.text(i + w / 2, tri[c]["gpu"] + 8, f"{tri[c]['gpu']:.0f}", ha="center", fontsize=8)
    ax.set_xticks(list(idx))
    ax.set_xticklabels([f"{c//1000000}" for c in xs])
    ax.set_xlabel("Количество кубов, млн")
    ax.set_ylabel("Ядро GS на GPU, мс")
    ax.legend(frameon=False, loc="upper left")
    tidy(ax)
    save(fig, "fig4_feed_cost")


def fig_pipeline():
    by = load_pipeline()
    names = [("CPU", "CPU-цикл", C_CPU, "o"), ("GPU", "compute-шейдер", C_KERNEL, "s"),
             ("GS", "геометрический шейдер", C_GS, "^")]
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
    save(fig, "fig5_pipeline")


def load_mask():
    rows = []
    with open(os.path.join(HERE, "mask.csv"), newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            rows.append(r)
    cpu, gpu = {}, {}
    for r in rows:
        if r["data"] != "proc":
            continue
        n = int(r["cubes"])
        if r["mode"] == "CPU":
            cpu[n] = {"ms": float(r["mask_ms"]), "visible": int(r["visible"])}
        else:
            gpu[n] = {"kernel": float(r["gpu_ms"]), "readback": float(r["readback_ms"]),
                      "expand": float(r["expand_ms"]), "total": float(r["total_ms"]),
                      "visible": int(r["visible"])}
    return cpu, gpu


def fig_mask():
    cpu, gpu = load_mask()
    xs = sorted(gpu)
    fig, (a1, a2) = plt.subplots(1, 2, figsize=(7.2, 3.2))

    a1.plot(xs, [cpu[c]["ms"] for c in xs], marker="o", ms=4, lw=1.6, color=C_CPU,
            label="CPU: тест + маска")
    a1.plot(xs, [gpu[c]["total"] for c in xs], marker="s", ms=4, lw=1.6, color=C_GS,
            label="GPU: всё (включая возврат)")
    a1.plot(xs, [gpu[c]["kernel"] for c in xs], marker="^", ms=4, lw=1.6, color=C_KERNEL,
            label="GPU: только ядро")
    a1.set_xscale("log")
    a1.set_yscale("log")
    a1.set_xlabel("Количество кубов, млн")
    a1.set_ylabel("Время на маску, мс")
    a1.set_title("(а) маска целиком", fontsize=10)
    a1.xaxis.set_major_locator(FixedLocator(xs))
    a1.xaxis.set_major_formatter(FixedFormatter([f"{c//1000000}" for c in xs]))
    a1.xaxis.set_minor_formatter(NullFormatter())
    a1.legend(frameon=False, loc="upper left", fontsize=8)
    tidy(a1)

    idx = range(len(xs))
    k = [gpu[c]["kernel"] for c in xs]
    rb = [gpu[c]["readback"] for c in xs]
    ex = [gpu[c]["expand"] for c in xs]
    a2.bar(idx, k, width=0.6, color=C_KERNEL, label="ядро на GPU")
    a2.bar(idx, rb, width=0.6, bottom=k, color=C_GS, label="чтение маски в RAM")
    a2.bar(idx, ex, width=0.6, bottom=[a + b for a, b in zip(k, rb)], color=C_GPU2,
           label="разбор маски на CPU")
    a2.set_xticks(list(idx))
    a2.set_xticklabels([f"{c//1000000}" for c in xs], fontsize=8)
    a2.set_xlabel("Количество кубов, млн")
    a2.set_ylabel("Время на кадр, мс")
    a2.set_title("(б) состав GPU-пути", fontsize=10)
    a2.legend(frameon=False, loc="upper left", fontsize=8)
    tidy(a2)

    fig.tight_layout()
    save(fig, "fig6_mask")


def main():
    cpu, pts, tri = load_proc()
    print("proc points:", len(cpu), len(pts), len(tri))
    fig_time(cpu, pts)
    fig_ns(cpu, pts)
    fig_breakdown(cpu, pts)
    fig_feed(pts, tri)
    fig_pipeline()
    fig_mask()


if __name__ == "__main__":
    main()
