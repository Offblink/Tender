#!/usr/bin/env python3
"""Generate Tender's custom Windows cursor set (.cur / .ani).

Design grid is 32x32 (hotspots are given in that space).  Icons are white
fills with a black outline so they stay readable on both light and dark
backgrounds, matching Tender's flat Metro language.

Outputs to assets/cursors/:
  arrow.cur ibeam.cur wait.ani appstarting.ani cross.cur up.cur hand.cur
  no.cur sizeall.cur sizens.cur sizewe.cur sizenwse.cur sizenesw.cur help.cur
  preview/*.png
"""
from __future__ import annotations

import math
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "assets", "cursors")
PREVIEW_DIR = os.path.join(OUT_DIR, "preview")

SS = 4  # supersampling factor


def _p(v):
    return v * SS


def new_mask(size):
    return Image.new("L", (size * SS, size * SS), 0)


def _scaled(pts, size):
    k = size * SS / 32.0
    return [(p[0] * k, p[1] * k) for p in pts]


def poly(mask, pts, size, fill=255):
    ImageDraw.Draw(mask).polygon(_scaled(pts, size), fill=fill)


def ellipse(mask, box, size, fill=255):
    k = size * SS / 32.0
    ImageDraw.Draw(mask).ellipse([box[0] * k, box[1] * k, box[2] * k, box[3] * k], fill=fill)


def line(mask, pts, width, size, fill=255):
    k = size * SS / 32.0
    ImageDraw.Draw(mask).line(_scaled(pts, size), fill=fill, width=max(1, int(round(width * k))), joint="curve")


def rounded_rect(mask, box, radius, size, fill=255):
    k = size * SS / 32.0
    ImageDraw.Draw(mask).rounded_rectangle(
        [box[0] * k, box[1] * k, box[2] * k, box[3] * k],
        radius=radius * k, fill=fill)


def compose(mask: Image.Image, size: int, outline=1.5) -> Image.Image:
    """White fill + black outline (dilation of the mask), downsampled."""
    outline_px = max(1, int(round(outline * SS * size / 32.0)))
    k = outline_px * 2 + 1
    dilated = mask.filter(ImageFilter.MaxFilter(k if k % 2 == 1 else k + 1))
    black = Image.new("RGBA", mask.size, (0, 0, 0, 0))
    black.putalpha(dilated)
    white = Image.new("RGBA", mask.size, (255, 255, 255, 0))
    white.putalpha(mask)
    out = Image.alpha_composite(black, white)
    return out.resize((size, size), Image.LANCZOS)


def arrow_mask(size, scale=1.0, ox=0.0, oy=0.0):
    pts = [(2, 2), (2, 22), (7, 17.5), (11.5, 27), (15.5, 25), (11, 16), (18.5, 16)]
    pts = [(2 + (x - 2) * scale + ox, 2 + (y - 2) * scale + oy) for x, y in pts]
    m = new_mask(size)
    poly(m, pts, size)
    return m


def dot_ring_mask(size, angle_deg=0.0, radius=6.8, dot_r=2.1, count=5, ox=0.0, oy=0.0,
                  chase_frame=None, frames=None):
    m = new_mask(size)
    for i in range(count):
        a = math.radians(angle_deg + i * 360.0 / count)
        r = dot_r
        if chase_frame is not None and frames:
            phase = (chase_frame / frames * count + i) % count
            # Wave size: leading dot bigger, trailing smaller; loops every 5 frames-equivalent.
            r = dot_r * (0.72 + 0.55 * (0.5 + 0.5 * math.cos(2 * math.pi * phase / count)))
        cx = 16 + ox + math.cos(a) * radius
        cy = 16 + oy + math.sin(a) * radius
        ellipse(m, (cx - r, cy - r, cx + r, cy + r), size)
    return m


def text_mask(mask, text, xy, font_size, size):
    k = size * SS / 32.0
    try:
        font = ImageFont.truetype("segoeuib.ttf", max(1, int(round(font_size * k))))
    except Exception:
        try:
            font = ImageFont.truetype("arialbd.ttf", max(1, int(round(font_size * k))))
        except Exception:
            font = ImageFont.load_default()
    ImageDraw.Draw(mask).text((xy[0] * k, xy[1] * k), text, fill=255, font=font, anchor="mm")


def draw_state(state: str, size: int, frame: int = 0, frames: int = 1) -> Image.Image:
    """Return RGBA image for a state at a given pixel size."""
    m = new_mask(size)
    if state == "arrow":
        m = arrow_mask(size)
    elif state == "ibeam":
        rounded_rect(m, (15.0, 5, 17.0, 27), 0.8, size)
        rounded_rect(m, (9, 4.5, 23, 7), 0.8, size)
        rounded_rect(m, (9, 25, 23, 27.5), 0.8, size)
    elif state == "cross":
        line(m, [(16, 4), (16, 13)], 2.0, size)
        line(m, [(16, 19), (16, 28)], 2.0, size)
        line(m, [(4, 16), (13, 16)], 2.0, size)
        line(m, [(19, 16), (28, 16)], 2.0, size)
        ellipse(m, (14.6, 14.6, 17.4, 17.4), size)
    elif state == "up":
        poly(m, [(16, 2.5), (26.5, 13.5), (19.5, 13.5), (19.5, 28.5), (12.5, 28.5), (12.5, 13.5), (5.5, 13.5)], size)
    elif state == "hand":
        # Pointing hand: index finger up, thumb to the left, palm at bottom.
        poly(m, [(12, 2), (16, 2), (16, 13.5), (19.5, 11.5), (22.5, 11.5), (24, 14.5),
                 (23.5, 17.5), (25, 20.5), (24, 24.5), (21, 28), (12, 28),
                 (8, 23), (7, 17), (9.5, 14), (12, 14)], size)
    elif state == "no":
        # Ring + slash
        ellipse(m, (7, 7, 25, 25), size)
        draw = ImageDraw.Draw(m)
        k = size * SS / 32.0
        draw.ellipse([9.2 * k, 9.2 * k, 22.8 * k, 22.8 * k], fill=0)
        line(m, [(10.2, 10.2), (21.8, 21.8)], 2.2, size)
    elif state == "wait":
        angle = (frame / frames) * 72.0
        m = dot_ring_mask(size, angle_deg=angle, radius=6.8, dot_r=2.15,
                          chase_frame=frame, frames=frames)
    elif state == "appstarting":
        am = arrow_mask(size, scale=0.80, ox=0.0, oy=0.0)
        angle = (frame / frames) * 72.0
        dm = dot_ring_mask(size, angle_deg=angle, radius=3.6, dot_r=1.15,
                           ox=7.2, oy=7.2, chase_frame=frame, frames=frames)
        from PIL import ImageChops
        m = ImageChops.lighter(am, dm)
    elif state == "sizeall":
        line(m, [(16, 5), (16, 27)], 2.0, size)
        line(m, [(5, 16), (27, 16)], 2.0, size)
        poly(m, [(16, 2.5), (21.5, 8.5), (18.2, 8.5), (18.2, 8.5), (13.8, 8.5), (10.5, 8.5)], size)
        poly(m, [(16, 29.5), (21.5, 23.5), (18.2, 23.5), (13.8, 23.5), (10.5, 23.5)], size)
        poly(m, [(2.5, 16), (8.5, 10.5), (8.5, 13.8), (8.5, 18.2), (8.5, 21.5)], size)
        poly(m, [(29.5, 16), (23.5, 10.5), (23.5, 13.8), (23.5, 18.2), (23.5, 21.5)], size)
    elif state == "sizens":
        line(m, [(16, 7), (16, 25)], 2.0, size)
        poly(m, [(16, 2.5), (22.5, 10), (18.2, 10), (13.8, 10), (9.5, 10)], size)
        poly(m, [(16, 29.5), (22.5, 22), (18.2, 22), (13.8, 22), (9.5, 22)], size)
    elif state == "sizewe":
        line(m, [(7, 16), (25, 16)], 2.0, size)
        poly(m, [(2.5, 16), (10, 9.5), (10, 13.8), (10, 18.2), (10, 22.5)], size)
        poly(m, [(29.5, 16), (22, 9.5), (22, 13.8), (22, 18.2), (22, 22.5)], size)
    elif state == "sizenwse":
        line(m, [(7, 7), (25, 25)], 2.2, size)
        poly(m, [(3.0, 3.0), (12.5, 5.0), (8.2, 8.2), (5.0, 12.5)], size)
        poly(m, [(29.0, 29.0), (19.5, 27.0), (23.8, 23.8), (27.0, 19.5)], size)
    elif state == "sizenesw":
        line(m, [(25, 7), (7, 25)], 2.2, size)
        poly(m, [(29.0, 3.0), (27.0, 12.5), (23.8, 8.2), (19.5, 5.0)], size)
        poly(m, [(3.0, 29.0), (5.0, 19.5), (8.2, 23.8), (12.5, 27.0)], size)
    elif state == "pin":
        ellipse(m, (9, 5, 23, 19), size)
        poly(m, [(16, 29), (9.5, 17), (22.5, 17)], size)
    elif state == "person":
        ellipse(m, (11, 4, 21, 14), size)
        ellipse(m, (6, 16, 26, 31), size)
    elif state == "help":
        am = arrow_mask(size, scale=0.86, ox=0.0, oy=0.0)
        hm = new_mask(size)
        ellipse(hm, (17.5, 17.5, 30.5, 30.5), size)
        # carve inner for ring? Keep filled badge with dark "?" via separate step not
        # available in two-tone compose; instead draw a ring + question glyph mask.
        hm = new_mask(size)
        ellipse(hm, (17.5, 17.5, 30.5, 30.5), size)
        d = ImageDraw.Draw(hm)
        k = size * SS / 32.0
        d.ellipse([19.4 * k, 19.4 * k, 28.6 * k, 28.6 * k], fill=0)
        tm = new_mask(size)
        text_mask(tm, "?", (24.0, 23.8), 9.5, size)
        from PIL import ImageChops
        m = ImageChops.lighter(am, ImageChops.lighter(hm, tm))
    else:
        raise ValueError(state)

    return compose(m, size)


# state -> hotspot in 32x32 space
HOTSPOTS = {
    "arrow": (2, 2),
    "ibeam": (16, 16),
    "wait": (16, 16),
    "appstarting": (2, 2),
    "cross": (16, 16),
    "up": (16, 3),
    "hand": (13, 3),
    "no": (16, 16),
    "sizeall": (16, 16),
    "sizens": (16, 16),
    "sizewe": (16, 16),
    "sizenwse": (16, 16),
    "sizenesw": (16, 16),
    "help": (2, 2),
    "pin": (16, 28),
    "person": (16, 16),
}

STATIC_STATES = ["arrow", "ibeam", "cross", "up", "hand", "no", "sizeall",
                 "sizens", "sizewe", "sizenwse", "sizenesw", "help", "pin", "person"]
ANIMATED_STATES = ["wait", "appstarting"]
STATIC_SIZES = [128, 96, 64, 48, 32]
ANI_SIZES = [64, 48, 32]
ANI_FRAMES = 15
ANI_DISP_RATE = 5  # 5 * 16.67ms ≈ 83ms/frame


def bgra_bottom_up(img: Image.Image) -> bytes:
    rgba = img.convert("RGBA")
    w, h = rgba.size
    px = rgba.load()
    out = bytearray()
    for y in range(h - 1, -1, -1):
        for x in range(w):
            r, g, b, a = px[x, y]
            out += bytes((b, g, r, a))
    return bytes(out)


def cur_entry_bytes(img: Image.Image, hotspot_xy) -> bytes:
    w, h = img.size
    hx, hy = hotspot_xy
    xor = bgra_bottom_up(img)
    and_row = ((w + 31) // 32) * 4
    and_mask = bytes(and_row * h)
    bih = struct.pack(
        "<IiiHHIIiiII",
        40, w, h * 2, 1, 32, 0, len(xor) + len(and_mask), 0, 0, 0, 0,
    )
    return bih + xor + and_mask


def make_cur(images, hotspots) -> bytes:
    """images: list[(size, RGBA)], hotspots: list[(hx,hy)] matching."""
    entries = []
    payloads = []
    for (size, img), (hx, hy) in zip(images, hotspots):
        payload = cur_entry_bytes(img, (hx, hy))
        entries.append((size, hx, hy, len(payload)))
        payloads.append(payload)
    dir_size = 6 + 16 * len(entries)
    out = bytearray()
    out += struct.pack("<HHH", 0, 2, len(entries))  # type 2 = cursor
    offset = dir_size
    for size, hx, hy, ln in entries:
        w = 0 if size >= 256 else size
        out += struct.pack("<BBBBHHII", w, w, 0, 0, hx, hy, ln, offset)
        offset += ln
    for p in payloads:
        out += p
    return bytes(out)


def write_cur(path, state):
    images = []
    hotspots = []
    for size in STATIC_SIZES:
        images.append((size, draw_state(state, size)))
        bx, by = HOTSPOTS[state]
        hotspots.append((round(bx * size / 32.0), round(by * size / 32.0)))
    with open(path, "wb") as f:
        f.write(make_cur(images, hotspots))


def riff_chunk(fourcc: bytes, data: bytes) -> bytes:
    pad = b"\x00" if len(data) & 1 else b""
    return fourcc + struct.pack("<I", len(data)) + data + pad


def list_chunk(form: bytes, children: bytes) -> bytes:
    data = form + children
    pad = b"\x00" if len(data) & 1 else b""
    return b"LIST" + struct.pack("<I", len(data)) + data + pad


def write_ani(path, state):
    frames = []
    for frame in range(ANI_FRAMES):
        images = []
        hotspots = []
        for size in ANI_SIZES:
            images.append((size, draw_state(state, size, frame=frame, frames=ANI_FRAMES)))
            bx, by = HOTSPOTS[state]
            hotspots.append((round(bx * size / 32.0), round(by * size / 32.0)))
        frames.append(make_cur(images, hotspots))

    anih = struct.pack("<9I", 36, ANI_FRAMES, ANI_FRAMES, 0, 0, 32, 1,
                       ANI_DISP_RATE, 0x1)  # AF_ICON
    info = list_chunk(b"INFO", riff_chunk(b"INAM", b"Tender\x00"))
    body = riff_chunk(b"anih", anih) + info
    fram_children = b"".join(riff_chunk(b"icon", f) for f in frames)
    body += list_chunk(b"fram", fram_children)
    riff = b"RIFF" + struct.pack("<I", len(body) + 4) + b"ACON" + body
    with open(path, "wb") as f:
        f.write(riff)


def save_previews():
    os.makedirs(PREVIEW_DIR, exist_ok=True)
    for state in STATIC_STATES + ANIMATED_STATES:
        img = draw_state(state, 64, frame=0, frames=ANI_FRAMES if state in ANIMATED_STATES else 1)
        # Composite over mid gray for preview readability.
        bg = Image.new("RGBA", img.size, (128, 128, 128, 255))
        Image.alpha_composite(bg, img).convert("RGB").save(
            os.path.join(PREVIEW_DIR, f"{state}.png"))


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    os.makedirs(PREVIEW_DIR, exist_ok=True)
    for state in STATIC_STATES:
        write_cur(os.path.join(OUT_DIR, f"{state}.cur"), state)
        print("wrote", f"{state}.cur")
    for state in ANIMATED_STATES:
        write_ani(os.path.join(OUT_DIR, f"{state}.ani"), state)
        print("wrote", f"{state}.ani")
    save_previews()
    print("previews:", PREVIEW_DIR)


if __name__ == "__main__":
    main()
