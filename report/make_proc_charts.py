#!/usr/bin/env python
"""Charts for the 5M..500M cull-only sweep (procedural data)."""
import csv
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
CSV = os.path.join(HERE, "cull_proc.csv")
OUT_DIR = os.path.join(HERE, "charts")

BG = (11, 15, 20)
PANEL = (17, 22, 30)
GRID = (34, 42, 54)
FG = (222, 230, 240)
DIM = (130, 142, 158)
C_CPU = (255, 176, 71)
C_GS = (255, 105, 105)
C_GPU = (90, 200, 255)


def font(size, bold=False):
    name = "segoeuib.ttf" if bold else "segoeui.ttf"
    try:
        return ImageFont.truetype("C:/Windows/Fonts/" + name, size)
    except OSError:
        return ImageFont.load_default()


def load():
    cpu, gs = [], []
    with open(CSV, newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            if r["feed"] == "points" or r["mode"] == "CPU":
                pass
            row = {k: (float(v) if k != "feed" and k != "mode" else v) for k, v in r.items()}
            row["cubes"] = int(row["cubes"])
            if r["feed"] == "tri":  # triangle comparison kept separately
                continue
            (cpu if r["mode"] == "CPU" else gs).append(row)
    cpu.sort(key=lambda r: r["cubes"])
    gs.sort(key=lambda r: r["cubes"])
    # the CPU side runs the same loop for both feeds, so drop the duplicates
    seen = set()
    uniq = []
    for r in cpu:
        if r["cubes"] in seen:
            continue
        seen.add(r["cubes"])
        uniq.append(r)
    return uniq, gs


def nice_log_ticks(lo, hi):
    out = []
    e = math.floor(math.log10(lo))
    while 10 ** e <= hi * 10:
        for m in (1, 2, 5):
            v = m * 10 ** e
            if lo / 1.4 <= v <= hi * 1.4:
                out.append(v)
        e += 1
    return sorted(set(out))


def axes(img, d, L, R, T, B, W, H, x0, x1, y0, y1, ylog, ylabel, xticks):
    def sx(x):
        return L + (math.log10(x) - math.log10(x0)) / (math.log10(x1) - math.log10(x0)) * (W - L - R)

    def sy(y):
        t = ((math.log10(y) - math.log10(y0)) / (math.log10(y1) - math.log10(y0))) if ylog \
            else ((y - y0) / (y1 - y0))
        return H - B - t * (H - T - B)

    d.rectangle([L, T, W - R, H - B], fill=PANEL)
    f_tick, f_axis = font(18), font(22)

    for v in xticks:
        x = sx(v)
        d.line([(x, T), (x, H - B)], fill=GRID)
        lbl = f"{v/1e6:.0f}M" if v >= 1e6 else f"{v/1e3:.0f}k"
        d.text((x - 18, H - B + 12), lbl, font=f_tick, fill=DIM)

    if ylog:
        yt = nice_log_ticks(y0, y1)
    else:
        step = y1 / 6.0
        yt = [i * step for i in range(0, 7)]
    for v in yt:
        if v <= 0:
            continue
        y = sy(v)
        if y < T or y > H - B:
            continue
        d.line([(L, y), (W - R, y)], fill=GRID)
        lbl = f"{v:g}" if v >= 10 else f"{v:.1f}"
        d.text((L - 20 - 7 * len(lbl), y - 10), lbl, font=f_tick, fill=DIM)

    d.text((L, H - B + 52), "количество кубов (log)", font=f_axis, fill=DIM)
    tmp = Image.new("RGBA", (620, 40), (0, 0, 0, 0))
    ImageDraw.Draw(tmp).text((0, 0), ylabel, font=f_axis, fill=DIM)
    rot = tmp.rotate(90, expand=True)
    img.paste(rot, (14, (H - B + T) // 2 - rot.size[1] // 2), rot)
    return sx, sy


def chart_lines(cpu, gs):
    W, H, L, R, T, B = 1600, 900, 140, 60, 130, 110
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)
    d.text((L, 36), "Отсечение: CPU против GS + возврат списка, 5 … 500 млн кубов",
           font=font(32, True), fill=FG)
    d.text((L, 82), "процедурные данные (без хранения на куб), лог-лог, 1 кадр = 1 полный проход",
           font=font(20), fill=DIM)

    xs = [r["cubes"] for r in cpu] + [r["cubes"] for r in gs]
    ys = [r["total_ms"] for r in cpu] + [r["total_ms"] for r in gs] + [r["gpu_ms"] for r in gs]
    x0, x1 = min(xs) * 0.75, max(xs) * 1.3
    y0, y1 = min(ys) * 0.5, max(ys) * 1.7
    xt = nice_log_ticks(x0, x1)
    sx, sy = axes(img, d, L, R, T, B, W, H, x0, x1, y0, y1, True,
                  "миллисекунд на кадр (log)", xt)

    series = [
        ("CPU: цикл + сборка индексов", [(r["cubes"], r["total_ms"]) for r in cpu], C_CPU, 4),
        ("GS: всего (ядро + чтение списка)", [(r["cubes"], r["total_ms"]) for r in gs], C_GS, 4),
        ("GS: только ядро на GPU", [(r["cubes"], r["gpu_ms"]) for r in gs], C_GPU, 3),
    ]
    for _, pts, color, w in series:
        xy = [(sx(x), sy(y)) for x, y in pts]
        d.line(xy, fill=color, width=w, joint="curve")
        for px, py in xy:
            d.ellipse([px - 6, py - 6, px + 6, py + 6], fill=color, outline=BG, width=2)

    lx, ly = W - R - 560, T + 24
    for i, (label, _, color, _) in enumerate(series):
        yy = ly + i * 36
        d.line([(lx, yy + 10), (lx + 44, yy + 10)], fill=color, width=4)
        d.text((lx + 56, yy), label, font=font(19), fill=FG)

    # last-point annotations
    for _, pts, color, _ in series:
        x, y = pts[-1]
        d.text((sx(x) - 210, sy(y) - 30), f"{y:,.0f} мс", font=font(19), fill=color)

    p = os.path.join(OUT_DIR, "cull_proc_time.png")
    img.save(p)
    print("wrote", p)


def chart_breakdown(cpu, gs):
    W, H, L, R, T, B = 1600, 900, 140, 70, 130, 110
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)
    d.text((L, 36), "Из чего состоит время GS-пути", font=font(32, True), fill=FG)
    d.text((L, 82), "столбцы: ядро на GPU + чтение списка в RAM; линия: CPU-цикл для того же облака",
           font=font(20), fill=DIM)

    n = len(gs)
    ymax = max(max(r["total_ms"] for r in gs), max(r["total_ms"] for r in cpu)) * 1.08
    # round the axis top up to a whole number of ticks
    for step in (500, 1000, 2000, 2500):
        if ymax / step <= 7:
            break
    ymax = math.ceil(ymax / step) * step
    plot_w = W - L - R
    slot = plot_w / n
    bar_w = slot * 0.55

    def sy(y):
        return H - B - (y / ymax) * (H - T - B)

    # y grid
    ticks = int(round(ymax / step))
    for i in range(0, ticks + 1):
        v = i * step
        y = sy(v)
        d.line([(L, y), (W - R, y)], fill=GRID)
        lbl = f"{v:,.0f}"
        d.text((L - 20 - 8 * len(lbl), y - 10), lbl, font=font(18), fill=DIM)

    f_lbl = font(17)
    for i, r in enumerate(gs):
        cx = L + slot * (i + 0.5)
        gpu_h = sy(0) - sy(r["gpu_ms"])
        rb_h = sy(r["gpu_ms"]) - sy(r["gpu_ms"] + r["readback_ms"])
        d.rectangle([cx - bar_w / 2, sy(0) - gpu_h, cx + bar_w / 2, sy(0)], fill=C_GPU)
        d.rectangle([cx - bar_w / 2, sy(0) - gpu_h - rb_h, cx + bar_w / 2, sy(0) - gpu_h],
                    fill=C_GS)
        lbl = f"{r['cubes']/1e6:.0f}M"
        d.text((cx - 20, H - B + 12), lbl, font=font(18), fill=DIM)
        tot = r["gpu_ms"] + r["readback_ms"]
        d.text((cx - 26, sy(tot) - 26), f"{tot:,.0f}", font=f_lbl, fill=FG)

    # CPU line
    pts = [(L + slot * (i + 0.5), sy(r["total_ms"])) for i, r in enumerate(cpu)]
    d.line(pts, fill=C_CPU, width=4)
    for px, py in pts:
        d.ellipse([px - 6, py - 6, px + 6, py + 6], fill=C_CPU, outline=BG, width=2)

    d.text((L, H - B + 52), "количество кубов", font=font(22), fill=DIM)
    tmp = Image.new("RGBA", (620, 40), (0, 0, 0, 0))
    ImageDraw.Draw(tmp).text((0, 0), "миллисекунд на кадр", font=font(22), fill=DIM)
    rot = tmp.rotate(90, expand=True)
    img.paste(rot, (14, (H - B + T) // 2 - rot.size[1] // 2), rot)

    lx, ly = W - R - 430, T + 20
    for i, (label, color) in enumerate([("ядро GS на GPU", C_GPU),
                                        ("чтение списка в RAM", C_GS),
                                        ("CPU-цикл", C_CPU)]):
        yy = ly + i * 34
        d.rectangle([lx, yy + 4, lx + 26, yy + 22], fill=color)
        d.text((lx + 38, yy), label, font=font(19), fill=FG)

    p = os.path.join(OUT_DIR, "cull_proc_breakdown.png")
    img.save(p)
    print("wrote", p)


def main():
    cpu, gs = load()
    print("cpu points:", len(cpu), "gs points:", len(gs))
    chart_lines(cpu, gs)
    chart_breakdown(cpu, gs)


if __name__ == "__main__":
    sys.exit(main())
