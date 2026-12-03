#!/usr/bin/env python3

import os
import pathlib
import re
import subprocess
import sys
import unicodedata
from PIL import Image, ImageDraw, ImageFont

root = pathlib.Path(__file__).resolve().parents[1]
output = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else root / 'docs/preview.png'
env = dict(os.environ, TERM='xterm-256color', COLORTERM='truecolor', LANG='C.UTF-8')
env.pop('NO_COLOR', None)
raw = subprocess.check_output([str(root / 'kor'), '--width', '110', '--color', 'always'], env=env).decode()
font = ImageFont.truetype('/usr/share/fonts/google-noto/NotoSansMono-Regular.ttf', 18)
bold = ImageFont.truetype('/usr/share/fonts/google-noto/NotoSansMono-Bold.ttf', 18)
cw, ch = font.getlength('M'), 27
lines = raw.strip('\n').splitlines()
bg, fg = '#10151e', '#d6dfeb'
img = Image.new('RGB', (round(110 * cw + 64), len(lines) * ch + 100), bg)
d = ImageDraw.Draw(img)
d.rounded_rectangle((1, 1, img.width - 2, img.height - 2), radius=14, outline='#293445', width=2)
d.line((2, 43, img.width - 3, 43), fill='#293445')
for x, color in ((22, '#e86c72'), (43, '#e4ba68'), (64, '#7dc4a4')):
    d.ellipse((x, 17, x + 9, 26), fill=color)
d.text((img.width / 2 - 38, 9), 'kor / zsh', font=font, fill='#8090a8')
ansi = ['#2e3440', '#ec6b72', '#8ac78e', '#e5c878', '#6899ef', '#c49bea', '#6dc8da', '#e2e9f3']

def color256(n):
    if n < 16:
        return ansi[n % 8]
    if n < 232:
        n -= 16
        levels = [0, 95, 135, 175, 215, 255]
        return tuple(levels[i] for i in (n // 36, n // 6 % 6, n % 6))
    v = 8 + (n - 232) * 10
    return (v, v, v)

for row, line in enumerate(lines):
    pos, color, heavy, dim = 0, fg, False, False
    for part in re.split(r'(\x1b\[[0-9;]*m)', line):
        if part.startswith('\x1b['):
            codes = [int(v) for v in part[2:-1].split(';') if v] or [0]
            i = 0
            while i < len(codes):
                code = codes[i]
                if code == 0:
                    color, heavy, dim = fg, False, False
                elif code == 1:
                    heavy = True
                elif code == 2:
                    dim = True
                elif 30 <= code <= 37:
                    color = ansi[code - 30]
                elif 90 <= code <= 97:
                    color = ansi[code - 90]
                elif code == 39:
                    color = fg
                elif code == 38 and i + 2 < len(codes) and codes[i + 1] == 5:
                    color = color256(codes[i + 2]); i += 2
                i += 1
            continue
        ink = color
        if dim:
            rgb = Image.new('RGB', (1, 1), color).getpixel((0, 0))
            ink = tuple(round(v * .55) for v in rgb)
        for c in part:
            d.text((32 + pos * cw, 60 + row * ch), c, font=bold if heavy else font, fill=ink)
            if not unicodedata.combining(c):
                pos += 2 if unicodedata.east_asian_width(c) in 'WF' else 1
output.parent.mkdir(parents=True, exist_ok=True)
img.save(output)
print(output)
