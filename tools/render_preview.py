#!/usr/bin/env python3
"""Render preview images of the GruClock display pages for the documentation.

Uses the same layout as src/clock/ClockPages.cpp and the same 5x7 font as the display
(data/web/js/font5x7.js). Output: docs/images/page-*.png (480x480, 2x scale).

Usage (from the repository root):  pip install pillow  &&  python tools/render_preview.py
"""
import os
import re

from PIL import Image, ImageDraw

REPO = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
OUT = os.path.join(REPO, "docs", "images")
FONT_JS = os.path.join(REPO, "data", "web", "js", "font5x7.js")
SCALE = 2
SEG = [0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F]

font = [int(x) for x in re.search(r"\[([0-9,]+)\]", open(FONT_JS, encoding="utf-8").read()).group(1).split(",")]


def hsv(h):
    h %= 360
    region, rem = h // 60, (h % 60) * 255 // 60
    r, g, b = [(255, rem, 0), (255 - rem, 255, 0), (0, 255, rem), (0, 255 - rem, 255), (rem, 0, 255), (255, 0, 255 - rem)][region]
    return (r, g, b)


class Screen:
    def __init__(self):
        self.img = Image.new("RGB", (240 * SCALE, 240 * SCALE), (0, 0, 0))
        self.d = ImageDraw.Draw(self.img)

    def rect(self, x, y, w, h, color, r=0):
        if w <= 0 or h <= 0:
            return
        box = [x * SCALE, y * SCALE, (x + w) * SCALE - 1, (y + h) * SCALE - 1]
        if r > 0:
            self.d.rounded_rectangle(box, radius=r * SCALE, fill=color)
        else:
            self.d.rectangle(box, fill=color)

    def digit(self, x, y, w, h, t, digit, color):
        ln = (h - 3 * t) // 2
        rects = [(x + t, y, w - 2 * t, t), (x + w - t, y + t, t, ln), (x + w - t, y + 2 * t + ln, t, ln),
                 (x + t, y + 2 * t + 2 * ln, w - 2 * t, t), (x, y + 2 * t + ln, t, ln), (x, y + t, t, ln),
                 (x + t, y + t + ln, w - 2 * t, t)]
        for i, r in enumerate(rects):
            if (SEG[digit] >> i) & 1:
                self.rect(*r, color, t // 3)

    def text(self, x, y, size, color, s, align="left", anchor=0):
        data = s.encode("cp437")
        w = len(data) * 6 * size
        if align == "center":
            x = (240 - w) // 2
        elif align == "right":
            x = anchor - w
        for i, ch in enumerate(data):
            for col in range(5):
                line = font[ch * 5 + col]
                for row in range(8):
                    if (line >> row) & 1:
                        self.rect(x + i * 6 * size + col * size, y + row * size, size, size, color)

    def save(self, name):
        os.makedirs(OUT, exist_ok=True)
        self.img.save(os.path.join(OUT, name))


def clock(hh, mm, ss, color, seconds=True, bar=False):
    s = Screen()
    y = 34 if seconds else 72
    for x, d in zip((6, 62, 130, 186), (hh // 10, hh % 10, mm // 10, mm % 10)):
        s.digit(x, y, 48, 96, 10, d, color)
    s.rect(115, y + 26, 10, 10, color, 3)
    s.rect(115, y + 60, 10, 10, color, 3)
    if seconds:
        s.digit(91, 152, 26, 50, 6, ss // 10, color)
        s.digit(123, 152, 26, 50, 6, ss % 10, color)
    if bar:  # seconds bar: clockwise from the top center, 960 px per minute
        length = 960 * ss // 60
        segs = [(0, 120), (120, 360), (360, 600), (600, 840), (840, 960)]
        for i, (a, b) in enumerate(segs):
            lo, hi = max(0, a), min(length, b)
            if lo >= hi:
                continue
            o, n = lo - a, hi - lo
            r = [(120 + o, 0, n, 4), (236, o, 4, n), (240 - o - n, 236, n, 4), (0, 240 - o - n, 4, n), (o, 0, n, 4)][i]
            s.rect(*r, color)
    return s


def date(weekday, day, month, year, color):
    s = Screen()
    s.text(0, 16, 3, color, weekday, "center")
    if day < 10:
        s.digit(90, 52, 60, 110, 12, day, color)
    else:
        s.digit(54, 52, 60, 110, 12, day // 10, color)
        s.digit(126, 52, 60, 110, 12, day % 10, color)
    s.text(0, 178, 3, color, month, "center")
    s.text(0, 210, 3, color, str(year), "center")
    return s


def countdown(title, target, days, workdays, hours, minutes, hms, color):
    s = Screen()
    s.text(0, 8, 3, color, title, "center")
    s.text(0, 40, 2, color, target, "center")
    s.rect(10, 62, 220, 1, color)
    for i, (label, value) in enumerate(zip(("Tage", "Arbeitstage", "Stunden", "Minuten"), (days, workdays, hours, minutes))):
        s.text(10, 74 + 24 * i, 2, color, label)
        s.text(0, 74 + 24 * i, 2, color, f"{value:,}".replace(",", "."), "right", 230)
    size = 4 if len(hms) <= 9 else 3
    s.text(0, 184 if size == 4 else 190, size, color, hms, "center")
    return s


if __name__ == "__main__":
    white = (255, 255, 255)
    clock(10, 24, 37, white).save("page-clock.png")
    clock(10, 24, 42, hsv(42 * 6), seconds=False, bar=True).save("page-clock-bar.png")
    date("Dienstag", 24, "November", 2026, white).save("page-date.png")
    countdown("Neue Lage", "31.12.2026 18:00", 37, 26, 895, 53736, "895:36:21", hsv(200)).save("page-countdown.png")
    print("written to", os.path.abspath(OUT))
