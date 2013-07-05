#!/usr/bin/env python
"""Plain-language diagrams for the report.

The point is that a reader who has never heard of frustum culling must still
follow what the demo does and why the three paths differ. No GL calls, no buffer
names, no byte counts of indirect arguments — only what happens to the cubes.
"""
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, FancyArrowPatch, Polygon, Rectangle

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "figures")
os.makedirs(OUT, exist_ok=True)

INK = "#1a1a1a"
GREY = "#8a8a8a"
CPU_C = "#D55E00"
GPU_C = "#0072B2"
MASK_C = "#009E73"
C_EXTRA = "#CC79A7"
FILL = "#f2f2f2"

plt.rcParams.update({
    "font.family": "DejaVu Sans",
    "font.size": 9,
    "savefig.dpi": 300,
    "savefig.bbox": "tight",
})


def save(fig, name):
    for ext in ("png", "pdf"):
        p = os.path.join(OUT, f"{name}.{ext}")
        fig.savefig(p, facecolor="white")
        print("wrote", p)
    plt.close(fig)


def box(ax, x, y, w, h, text, edge, face="white", size=9, weight="normal", lw=1.2, radius=0.9):
    ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle=f"round,pad=0,rounding_size={radius}",
                                linewidth=lw, edgecolor=edge, facecolor=face, zorder=3))
    ax.text(x + w / 2, y + h / 2, text, ha="center", va="center", fontsize=size,
            color=INK, weight=weight, zorder=4, linespacing=1.35)


def arrow(ax, p0, p1, color=GREY, lw=1.3, style="-|>", rad=0.0, dashed=False):
    ax.add_patch(FancyArrowPatch(p0, p1, arrowstyle=style, mutation_scale=12, linewidth=lw,
                                 color=color, shrinkA=2, shrinkB=2, zorder=2,
                                 connectionstyle=f"arc3,rad={rad}",
                                 linestyle="--" if dashed else "-"))


def cube(ax, cx, cy, s, color, alpha=1.0):
    ax.add_patch(Rectangle((cx - s / 2, cy - s / 2), s, s, facecolor=color, alpha=alpha,
                           edgecolor=INK, linewidth=0.8, zorder=5))


def fig_what():
    fig, ax = plt.subplots(figsize=(6.6, 3.5))
    ax.set_xlim(0, 100)
    ax.set_ylim(0, 100)
    ax.axis("off")

    # the pyramid of what the camera can see, drawn as a trapezoid
    ax.add_patch(Polygon([[25, 38], [80, 18], [80, 82], [25, 62]], closed=True,
                         facecolor="#e8f1fa", edgecolor=GPU_C, linewidth=1.4, zorder=1))
    ax.plot([10, 25], [50, 38], color=INK, lw=1.0, zorder=2)
    ax.plot([10, 25], [50, 62], color=INK, lw=1.0, zorder=2)
    ax.plot([25, 25], [38, 62], color=GPU_C, lw=1.0, ls=":", zorder=2)
    ax.text(10, 52, "камера", fontsize=10, color=INK, weight="bold")
    ax.annotate("всё, что попадает\nв кадр", xy=(33, 52), xytext=(11, 80), fontsize=10,
                color=GPU_C, ha="left", va="center",
                arrowprops=dict(arrowstyle="->", color=GPU_C, lw=1.0, ls=":"))

    for x, y in [(40, 50), (55, 45), (65, 60), (70, 35)]:
        cube(ax, x, y, 5.5, "#f4a261")
    for x, y in [(30, 25), (18, 72), (85, 30), (50, 80)]:
        cube(ax, x, y, 5.5, "#d9d9d9")

    ax.annotate("рисуем", xy=(65, 60), xytext=(84, 62), fontsize=9.5, color="#b5651d",
                arrowprops=dict(arrowstyle="->", color="#b5651d", lw=1.0))
    ax.annotate("не рисуем:\nэкономия времени", xy=(50, 82.5), xytext=(57, 90), fontsize=9.5,
                color=GREY, ha="center",
                arrowprops=dict(arrowstyle="->", color=GREY, lw=1.0))

    ax.text(50, 6, "отсечение — это решение по каждому кубику: рисовать его или нет",
            fontsize=10.5, ha="center", color=INK, weight="bold")
    ax.text(50, 1, "в демке кубиков от 100 тысяч до 500 миллионов, и 77 % из них в кадр не попадают",
            fontsize=8.5, ha="center", color=GREY)
    save(fig, "scheme1_what")


def fig_paths():
    fig, ax = plt.subplots(figsize=(7.2, 4.4))
    ax.set_xlim(0, 100)
    ax.set_ylim(0, 100)
    ax.axis("off")

    ax.text(1, 95, "три способа решить, что рисовать", fontsize=12, weight="bold", color=INK)
    ax.text(1, 90.5, "разница — где считается ответ и как он добирается до экрана",
            fontsize=9, color=GREY)

    rows = [
        (64, CPU_C, "CPU", [
            ("CPU проверяет\nкубики по одному", 2, 26),
            ("видимые уезжают\nна видеокарту\n48 байт на кубик", 31, 26),
            ("рисуем", 60, 16),
        ]),
        (38, GPU_C, "видеокарта, ответ не нужен", [
            ("видеокарта проверяет\nвсе кубики сразу", 2, 26),
            ("ответ остаётся\nвнутри видеокарты", 31, 26),
            ("рисуем", 60, 16),
        ]),
        (12, MASK_C, "видеокарта + маска в память", [
            ("видеокарта проверяет\nвсе кубики сразу", 1, 25),
            ("ответ: 1 бит\nна кубик", 29, 17),
            ("биты в память:\n12 КБ на 100 тыс.", 49, 22),
            ("CPU разворачивает\nбиты в список", 74, 21),
        ]),
    ]

    for y, color, title, boxes in rows:
        ax.text(1.5, y + 19, title, fontsize=9.5, color=color, weight="bold")
        x_prev = None
        for text, x, w in boxes:
            box(ax, x, y, w, 15, text, color, face="#ffffff", size=7.8)
            if x_prev is not None:
                arrow(ax, (x_prev, y + 7.5), (x, y + 7.5), color=color)
            x_prev = x + w
        ax.text(x_prev + 2.5, y + 7.5, "на экран", fontsize=8, color=color, va="center")
        arrow(ax, (x_prev, y + 7.5), (x_prev + 2, y + 7.5), color=color)

    ax.text(1, 3.5, "синим путём ответ остаётся на видеокарте — CPU не знает, сколько кубиков видно;\n"
                    "зелёным путём ответ возвращается, но не списком, а одним битом на кубик",
            fontsize=8.3, color=GREY, linespacing=1.5)
    save(fig, "scheme2_paths")


def fig_mask():
    fig, ax = plt.subplots(figsize=(6.8, 3.6))
    ax.set_xlim(0, 100)
    ax.set_ylim(0, 100)
    ax.axis("off")

    ax.text(2, 95, "как выглядит маска", fontsize=12, weight="bold", color=INK)
    ax.text(2, 89, "кубик в кадре — 1, за кадром — 0; восемь кубиков помещаются в один байт",
            fontsize=8.6, color=GREY)

    pattern = [
        "00000000",
        "00111000",
        "01111100",
        "01111110",
        "00111100",
        "00011000",
        "00000000",
        "00000000",
    ]
    cell, x0, y0 = 5.2, 7, 32
    for r, row in enumerate(pattern):
        for c, ch in enumerate(row):
            on = ch == "1"
            ax.add_patch(Rectangle((x0 + c * cell, y0 + (7 - r) * cell), cell - 0.6, cell - 0.6,
                                   facecolor="#f4a261" if on else "#efefef",
                                   edgecolor=INK, linewidth=0.6,
                                   alpha=1.0 if on else 0.8, zorder=3))
            ax.text(x0 + c * cell + (cell - 0.6) / 2, y0 + (7 - r) * cell + (cell - 0.6) / 2,
                    "1" if on else "0", ha="center", va="center", fontsize=6.5,
                    color="white" if on else GREY, zorder=4)

    ax.text(x0 + 4 * cell, 26, "64 кубика → 8 байт", fontsize=8.8, ha="center", color=INK)

    box(ax, 52, 71, 46, 15, "маска: 1 бит на любой кубик\n500 млн → 62 МБ",
        MASK_C, face="#f5fbf8", size=8.4)
    box(ax, 52, 51, 46, 15, "если возвращать список индексов:\n4 байта на видимый, 500 млн → 455 МБ",
        GREY, face="#fafafa", size=8.4)
    box(ax, 52, 31, 46, 15, "CPU выписывает номера единиц\n0.45 нс на бит",
        CPU_C, face="#fdf7f2", size=8.4)
    box(ax, 52, 11, 46, 15, "на экран уходят только они:\nостальное даже не отправлялось",
        GPU_C, face="#f5f9fd", size=8.4)

    arrow(ax, (48, 78.5), (52, 78.5), color=MASK_C)
    arrow(ax, (75, 71), (75, 66), color=INK)
    arrow(ax, (75, 51), (75, 46), color=INK)
    arrow(ax, (75, 31), (75, 26), color=INK)
    save(fig, "scheme3_mask")



def fig_flow():
    """The whole algorithm as a block diagram: no code, no GL names."""
    fig, ax = plt.subplots(figsize=(7.0, 5.0))
    ax.set_xlim(0, 100)
    ax.set_ylim(0, 100)
    ax.axis("off")

    def diamond(x, y, w, h, text, color):
        ax.add_patch(Polygon([[x + w / 2, y + h], [x + w, y + h / 2], [x + w / 2, y],
                              [x, y + h / 2]], closed=True, facecolor="#fffaf5",
                             edgecolor=color, linewidth=1.3, zorder=3))
        ax.text(x + w / 2, y + h / 2, text, ha="center", va="center", fontsize=8.0,
                color=INK, zorder=4, linespacing=1.3)

    def arr(p0, p1, color=INK, rad=0.0, style="-|>", ls="-"):
        ax.add_patch(FancyArrowPatch(p0, p1, arrowstyle=style, mutation_scale=11,
                                     linewidth=1.1, color=color, shrinkA=1, shrinkB=2,
                                     zorder=2, linestyle=ls,
                                     connectionstyle=f"arc3,rad={rad}"))

    def lbl(x, y, text, color=GREY, rot=0, size=7.6):
        ax.text(x, y, text, fontsize=size, color=color, ha="center", va="center",
                rotation=rot, zorder=5,
                bbox=dict(boxstyle="round,pad=0.15", facecolor="white", edgecolor="none"))

    ax.text(2, 96, "что делает алгоритм за один кадр", fontsize=12, weight="bold", color=INK)

    # ---- the per-cube loop lives inside a dashed frame
    ax.add_patch(FancyBboxPatch((2, 20), 48, 68, boxstyle="round,pad=0,rounding_size=1.2",
                                linewidth=1.0, edgecolor=GREY, facecolor="#fcfcfc",
                                linestyle=(0, (4, 3)), zorder=1))
    ax.text(4, 86.5, "повторяем для каждого кубика", fontsize=8.2, color=GREY)

    box(ax, 6, 71, 40, 11, "взять кубик:\nцентр и полуразмеры", INK, size=8.0)
    arr((26, 71), (26, 64))
    diamond(6, 42, 40, 22, "кубик целиком\nза границей кадра?", CPU_C)

    arr((14, 42), (14, 36), color=CPU_C)
    lbl(15.5, 39.5, "да", CPU_C)
    box(ax, 4, 27, 20, 9, "бит 0:\nне виден", GREY, face="#f7f7f7", size=7.8)

    arr((38, 42), (38, 36), color=MASK_C)
    lbl(36.5, 39.5, "нет", MASK_C)
    box(ax, 28, 27, 20, 9, "бит 1:\nвиден", MASK_C, face="#f5fbf8", size=7.8)

    # loop back to "take the next cube"
    ax.plot([38, 47.5, 47.5], [27, 27, 77], color=GREY, lw=1.0, ls="--", zorder=2)
    arr((47.5, 77), (46, 77), color=GREY, ls="--")
    lbl(50.2, 52, "следующий\nкубик", "#3a3a3a", rot=90, size=8.4)

    # ---- after the loop
    ax.add_patch(FancyArrowPatch((50, 78), (58, 78), arrowstyle="-|>", mutation_scale=14,
                                 linewidth=1.8, color=INK, zorder=2))
    ax.text(54, 82, "когда все проверены", fontsize=8.0, color=INK, ha="center",
            zorder=5)

    box(ax, 58, 72, 40, 12, "маска готова:\n1 бит на каждый кубик", MASK_C,
        face="#f5fbf8", size=8.0)
    arr((78, 72), (78, 65))
    box(ax, 58, 55, 40, 10, "скопировать маску\nв память компьютера", GPU_C, size=8.0)
    arr((78, 55), (78, 48))
    box(ax, 58, 38, 40, 10, "развернуть биты\nв номера кубиков", C_EXTRA, size=8.0)
    arr((78, 38), (78, 31))
    box(ax, 58, 21, 40, 10, "нарисовать только эти кубики", CPU_C, size=8.0)

    ax.text(2, 12, "кубик считается видимым, если хотя бы на одной стороне остался внутри кадра:\n"
                   "алгоритм может оставить лишний кубик, но никогда не выбросит видимый",
            fontsize=7.6, color=GREY, linespacing=1.5)
    save(fig, "scheme4_flow")


def main():
    fig_what()
    fig_paths()
    fig_mask()
    fig_flow()


if __name__ == "__main__":
    main()
