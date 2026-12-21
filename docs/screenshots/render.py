#!/usr/bin/env python3
"""Render a terminal transcript (plain text) as a terminal-window PNG.

usage: render.py TRANSCRIPT.txt OUTPUT.png "window title"

The text is drawn exactly as captured; only colours are added, chosen by the
shape of each line (prompt, error, job notice, test result). Nothing is
rewritten, reordered or invented.
"""
import re
import sys

from PIL import Image, ImageDraw, ImageFont

REGULAR = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf"

BG, BAR = "#0d1117", "#161b22"
FG, DIM = "#c9d1d9", "#8b949e"
GREEN, RED, YELLOW, BLUE, WHITE = "#3fb950", "#f85149", "#d29922", "#58a6ff", "#f0f6fc"


def segments(line):
    """Split a line into (text, colour, bold) pieces."""
    if line.startswith("mish> "):
        return [("mish> ", GREEN, True)] + ctrl_c(line[6:], WHITE)
    if line.startswith("$ "):
        return [("$ ", BLUE, True), (line[2:], WHITE, False)]
    for word, colour in (("PASS", GREEN), ("FAIL", RED), ("SKIP", YELLOW)):
        if line.startswith(word):
            return [(word, colour, True), (line[len(word):], FG, False)]
    if line.startswith("mish: "):
        return [(line, RED, False)]
    if re.match(r"^\[\d+\] ", line):
        return [(line, YELLOW, False)]
    if re.match(r"^(Summary:|traceability:|signal-safety:|\w+: \d+ passed)", line):
        return [(line, WHITE, True)]
    return ctrl_c(line, FG)


def ctrl_c(text, colour):
    """Show the terminal's echo of Ctrl+C (^C) in red."""
    out = []
    for i, part in enumerate(text.split("^C")):
        if i:
            out.append(("^C", RED, True))
        if part:
            out.append((part, colour, False))
    return out


def main():
    src, dst, title = sys.argv[1:4]
    text = open(src, encoding="utf-8", errors="replace").read().replace("\r", "")
    lines = [re.sub(r"[\x00-\x08\x0b-\x1f\x7f]", "", l).expandtabs(8) for l in text.rstrip("\n").split("\n")]

    size = 16
    font = ImageFont.truetype(REGULAR, size)
    try:
        bold = ImageFont.truetype(BOLD, size)
    except OSError:
        bold = font
    small = ImageFont.truetype(REGULAR, 13)

    cw = font.getlength("M")
    lh = int(size * 1.5)
    pad, bar = 22, 38
    cols = max(len(l) for l in lines)
    width = int(max(cols * cw + 2 * pad, 680))
    height = bar + 2 * pad + lh * len(lines)

    img = Image.new("RGB", (width, height), BG)
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, width, bar], fill=BAR)
    for i, c in enumerate(("#ff5f56", "#ffbd2e", "#27c93f")):
        d.ellipse([16 + i * 22, 13, 28 + i * 22, 25], fill=c)
    d.text((width / 2, bar / 2), title, fill=DIM, font=small, anchor="mm")

    y = bar + pad
    for line in lines:
        col = 0
        for piece, colour, is_bold in segments(line):
            d.text((pad + col * cw, y), piece, fill=colour, font=bold if is_bold else font)
            col += len(piece)
        y += lh

    img.save(dst, optimize=True)


if __name__ == "__main__":
    main()
