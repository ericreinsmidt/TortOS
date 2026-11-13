#!/usr/bin/env python3
"""Draw Lore's card: res/cards/classic/LORE.png.

Lore is Muse's books, a card of its own beside Muse's (Eric, 2026-11-12). Like
Muse and Favorites it is not a console, so there is no photograph to trace and
it is generated, the way tools/genmusecard.py draws Muse's.

THE ACCENT is aged parchment, #D8BB8C, chosen by Eric from the mockups of
2026-11-11. The same value is LORE_ACCENT in src/main.c; change one, change the
other.

The card matches the classic set by measurement, as Muse's does: 640x820, card
stock (28,31,42), a 12px accent rule at y=587, the name under it in
(239,239,244), 54px, baseline 727. The mark is a bookmark ribbon with a V notch
and a play triangle KNOCKED OUT of it back to the card stock, for the same
reason Muse's iPod has no strokes: a stroked mark thins to nothing at the 62% a
side card is drawn at. Drawn at 4x and scaled down, so its edges are smooth.

There is no fancy card yet: the set is photographs, and a book has none that
can ship. A fancy shelf borrows this one, as it borrows Favorites' (see
sys_card_paths in src/main.c).

    tools/genlorecard.py
"""
import os

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT = os.path.join(ROOT, "res", "fonts", "menu.ttf")
CLASSIC = os.path.join(ROOT, "res", "cards", "classic", "LORE.png")

PARCHMENT = (0xD8, 0xBB, 0x8C)
W, H = 640, 820
STOCK = (28, 31, 42)
LABEL = (239, 239, 244)
RULE_Y, RULE_H, RADIUS, SS = 587, 12, 28, 4
CX, CY = W // 2 * SS, 300 * SS


def bookmark(d, fill, stock):
    """A ribbon with a V notch, and a play triangle punched through it."""
    bw, bh = 200 * SS, 340 * SS
    x0, y0 = CX - bw // 2, CY - bh // 2
    notch = 70 * SS
    d.polygon([(x0, y0), (x0 + bw, y0), (x0 + bw, y0 + bh), (CX, y0 + bh - notch),
               (x0, y0 + bh)], fill=fill)
    d.rectangle([x0, y0, x0 + bw, y0 + 18 * SS], fill=fill)
    t = 78 * SS
    ty = y0 + 135 * SS
    d.polygon([(CX - t * 0.42, ty - t * 0.62), (CX - t * 0.42, ty + t * 0.62),
               (CX + t * 0.66, ty)], fill=stock)


def card(name, color):
    im = Image.new("RGBA", (W * SS, H * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, W * SS - 1, H * SS - 1], radius=RADIUS * SS,
                        fill=STOCK + (255,))
    d.rectangle([0, RULE_Y * SS, W * SS - 1, (RULE_Y + RULE_H) * SS - 1],
                fill=color + (255,))
    bookmark(d, color + (255,), STOCK + (255,))
    im = im.resize((W, H), Image.LANCZOS)
    d = ImageDraw.Draw(im)
    d.text((W // 2, 727), name, font=ImageFont.truetype(FONT, 54),
           fill=LABEL + (255,), anchor="ms")
    return im


if __name__ == "__main__":
    card("LORE", PARCHMENT).save(CLASSIC)
    print(CLASSIC)
