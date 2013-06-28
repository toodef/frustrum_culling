#!/usr/bin/env python
"""Draw the cull-only charts (CPU loop vs geometry shader + readback) with PIL."""
import csv
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
CSV = os.path.join(HERE, "cull_only.csv")
OUT_DIR = os.path.join(HERE, "charts")
os.makedirs(OUT_DIR, exist_ok=True)

BG = (11, 15, 20)
PANEL = (17, 22, 30)
GRID = (34, 42, 54)
FG = (222, 230, 240)
DIM = (130, 142, 158)
CPU_C = (255, 176, 71)
GS_C = (255, 105, 105)
COMPUTE_C = (80, 220, 150)


def load():
    rows = []
    with open(CSV, newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            rows.append({
                "mode": r["mode"],
                "cubes": int(r["cubes"]),
                "test": float(r["test_ms"]),
                "readback": float(r["readback_ms"]),
                "visible": int(r["visible"]),
            })
    return rows


def font(size, bold=False):
    name = "segoeuib.ttf" if bold else "segoeui.ttf"
    for base in ("C:/Windows/Fonts/", "/usr/share/fonts/truetype/dejavu/"):
        try:
            return ImageFont.truetype(os.path.join(base, name), size)
        except OSError:
            continue
    return ImageFont.load_default()


def nice_log_ticks(lo, hi):
    ticks = []
    e = math.floor(math.log10(lo))
    while 10 ** e <= hi * 10:
        for m in (1, 2, 5):
            v = m * 10 ** e
            if lo / 1.35 <= v <= hi * 1.35:
                ticks.append(v)
        e += 1
    return sorted(set(ticks))


def draw_chart(rows, value_fn, ylog, ylabel, title, subtitle, out_name, annotate):
    W, H = 1600, 900
    L, R, T, B = 130, 60, 130, 110
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)
    f_title, f_sub, f_axis, f_tick, f_lbl = font(34, True), font(20), font(22), font(18), font(17)

    d.text((L, 36), title, font=f_title, fill=FG)
    d.text((L, 82), subtitle, font=f_sub, fill=DIM)

    series = {}
    for r in rows:
        series.setdefault(r["mode"], []).append((r["cubes"], value_fn(r)))

    xs = [p[0] for v in series.values() for p in v]
    ys = [p[1] for v in series.values() for p in v]
    x0, x1 = min(xs) * 0.8, max(xs) * 1.25
    if ylog:
        y0, y1 = min(ys) * 0.6, max(ys) * 1.6
    else:
        y0, y1 = 0.0, max(ys) * 1.18

    def sx(x):
        return L + (math.log10(x) - math.log10(x0)) / (math.log10(x1) - math.log10(x0)) * (W - L - R)

    def sy(y):
        if ylog:
            t = (math.log10(y) - math.log10(y0)) / (math.log10(y1) - math.log10(y0))
        else:
            t = (y - y0) / (y1 - y0)
        return H - B - t * (H - T - B)

    d.rectangle([L, T, W - R, H - B], fill=PANEL)

    # grid + ticks
    xt = nice_log_ticks(x0, x1)
    for v in xt:
        x = sx(v)
        d.line([(x, T), (x, H - B)], fill=GRID)
        lbl = f"{v/1e6:.0f}M" if v >= 1e6 else f"{v/1e3:.0f}k"
        d.text((x - 18, H - B + 12), lbl, font=f_tick, fill=DIM)

    if ylog:
        yt = nice_log_ticks(y0, y1)
    else:
        step = max(1.0, round(y1 / 6.0, 1))
        yt = [i * step for i in range(0, 8)]
    for v in yt:
        if v <= 0:
            continue
        y = sy(v)
        if y < T or y > H - B:
            continue
        d.line([(L, y), (W - R, y)], fill=GRID)
        lbl = f"{v:g}" if v >= 1 else f"{v:.2f}"
        d.text((L - 20 - 7 * len(lbl), y - 10), lbl, font=f_tick, fill=DIM)

    d.text((L, H - B + 52), "количество кубов (log)", font=f_axis, fill=DIM)

    # rotated y label, drawn as its own image
    tmp = Image.new("RGBA", (600, 40), (0, 0, 0, 0))
    ImageDraw.Draw(tmp).text((0, 0), ylabel, font=f_axis, fill=DIM)
    rot = tmp.rotate(90, expand=True)
    img.paste(rot, (18, (H - B + T) // 2 - rot.size[1] // 2), rot)

    colors = {"CPU": CPU_C, "GS": GS_C, "GPU": COMPUTE_C}
    labels = {"CPU": "CPU: цикл + сборка индексов",
              "GS": "GS + возврат списка на CPU (без отрисовки)"}
    for mode in ("CPU", "GS"):
        if mode not in series:
            continue
        pts = sorted(series[mode])
        xy = [(sx(x), sy(y)) for x, y in pts]
        d.line(xy, fill=colors[mode], width=4, joint="curve")
        for (x, y), (px, py) in zip(pts, xy):
            d.ellipse([px - 7, py - 7, px + 7, py + 7], fill=colors[mode], outline=BG, width=2)

    # legend
    lx, ly = W - R - 520, T + 24
    for i, mode in enumerate(("CPU", "GS")):
        yy = ly + i * 34
        d.line([(lx, yy + 10), (lx + 42, yy + 10)], fill=colors[mode], width=4)
        d.ellipse([lx + 15, yy + 3, lx + 29, yy + 17], fill=colors[mode])
        d.text((lx + 54, yy), labels[mode], font=f_lbl, fill=FG)

    if annotate:
        for mode in ("CPU", "GS"):
            if mode not in series:
                continue
            pts = sorted(series[mode])
            x, y = pts[-1]
            px, py = sx(x), sy(y)
            txt = f"{y:.1f} мс ({y*1e6/x:.1f} нс/куб)"
            d.text((px - 250, py - 34), txt, font=f_lbl, fill=colors[mode])

    path = os.path.join(OUT_DIR, out_name)
    img.save(path)
    print("wrote", path)
    return path


def main():
    rows = load()
    draw_chart(
        rows,
        value_fn=lambda r: r["test"] + r["readback"],
        ylog=True,
        ylabel="время отсечения на кадр, мс (log)",
        title="Скорость frustum culling vs количество кубов",
        subtitle="500 тыс … 50 млн кубов · Intel Arc iGPU · один поток CPU против geometry shader с блокирующим чтением",
        out_name="cull_time.png",
        annotate=True,
    )
    draw_chart(
        rows,
        value_fn=lambda r: (r["test"] + r["readback"]) * 1e6 / r["cubes"],
        ylog=False,
        ylabel="наносекунд на один куб",
        title="Стоимость одного куба",
        subtitle="Плоские кривые = линейное масштабирование; высота кривой = цена одного теста",
        out_name="cull_ns_per_cube.png",
        annotate=False,
    )


if __name__ == "__main__":
    sys.exit(main())
