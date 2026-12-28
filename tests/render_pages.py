"""Draws the display commands written by pages.cpp as PNG pictures, and checks them.

Used by: ./test.sh --screenshots. Fails if a text does not fit its box, if something is
drawn outside the screen, if a command is unknown, or if sending only the changes gives
another picture than drawing the whole page.

The letters come from Liberation Sans, which has the same widths as the Arial of the real
display. The exact shapes on the display depend on the fonts made in the Nextion Editor.
"""

from pathlib import Path
import re
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFont

WIDTH, HEIGHT = 800, 480
BYTES_PER_SECOND = 230400 / 10
FONT_FILE = "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"
FONT_HEIGHTS = [24, 32, 40]  # as in nextion/README.md
TEXT = re.compile(r'(\d+),(\d+),(\d+),(\d+),(\d),(\d+),(\d+),([012]),1,1,"(.*)"', re.S)


def font_for_height(height):
    """Largest size whose letters, from top to bottom, are `height` pixels high."""
    size = height
    while sum(ImageFont.truetype(FONT_FILE, size).getmetrics()) > height:
        size -= 1
    return ImageFont.truetype(FONT_FILE, size)


FONTS = [font_for_height(h) for h in FONT_HEIGHTS]
problems = []


def rgb(color):
    """16 bit colour of the display to 24 bit."""
    color = int(color)
    return ((color >> 11) * 255 // 31, (color >> 5 & 63) * 255 // 63, (color & 31) * 255 // 31)


def check_box(name, command, x, y, w, h):
    if w <= 0 or h <= 0 or x < 0 or y < 0 or x + w > WIDTH or y + h > HEIGHT:
        problems.append(f"{name}: outside the screen: {command}")


def draw(image, name, command):
    """Carry out one command, like the display would."""
    canvas = ImageDraw.Draw(image)
    word, _, rest = command.partition(" ")
    if word == "fill":
        x, y, w, h, color = map(int, rest.split(","))
        check_box(name, command, x, y, w, h)
        canvas.rectangle((x, y, x + w - 1, y + h - 1), fill=rgb(color))
    elif word == "xstr" and (m := TEXT.fullmatch(rest)):
        x, y, w, h, font, color, back, align = map(int, m.groups()[:8])
        text = re.sub(r"\\(.)", r"\1", m.group(9))
        check_box(name, command, x, y, w, h)
        canvas.rectangle((x, y, x + w - 1, y + h - 1), fill=rgb(back))
        length = FONTS[font].getlength(text)
        if length > w or FONT_HEIGHTS[font] > h:
            problems.append(f"{name}: does not fit ({length:.0f} of {w} px): {text}")
        if text.endswith("..."):
            problems.append(f"{name}: text was cut: {text}")
        left = x + (w - length) * align / 2
        top = y + (h - sum(FONTS[font].getmetrics())) / 2
        canvas.text((left, top), text, font=FONTS[font], fill=rgb(color))
    elif word == "page":
        canvas.rectangle((0, 0, WIDTH, HEIGHT), fill=0)
    elif not (word == "get" or re.fullmatch(r"\w+=\d+", command)):
        problems.append(f"{name}: unknown command: {command}")


def main(source, target):
    target = Path(target)
    target.mkdir(parents=True, exist_ok=True)
    for old in target.glob("*.png"):
        old.unlink()
    screen = Image.new("RGB", (WIDTH, HEIGHT))
    pages = Path(source).read_text(encoding="latin-1").split("#page ")[1:]
    for page in pages:
        sent, full = page.split("#full\n")
        name, *commands = sent.splitlines()
        whole = Image.new("RGB", (WIDTH, HEIGHT))
        for command in commands:
            draw(screen, name, command)
        size = 0
        for command in full.splitlines():
            draw(whole, name, command)
            size += len(command) + 3
        if ImageChops.difference(screen, whole).getbbox():
            problems.append(f"{name}: the changes give another picture than the whole page")
            whole.save(target / f"{name}-whole.png")
        screen.save(target / f"{name}.png")
        print(f"{name:26} {size:6} bytes, {size / BYTES_PER_SECOND:.2f} s")
    for problem in dict.fromkeys(problems):
        print("PROBLEM", problem)
    print(f"{len(pages)} pages in {target}")
    return 1 if problems or not pages else 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
