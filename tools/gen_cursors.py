#!/usr/bin/env python3
"""Generate Tender's custom Windows cursor set (.cur / .ani).

Second-generation "glass / neon" design (2026-12-24): this deliberately drops
the old flat white-fill + heavy black-outline Metro icon look.

Design language:
  * thin deep-indigo edge (0.75px at 32px) instead of a thick black border;
  * semi-transparent glass fills with a white -> cool-cobalt vertical gradient;
  * Tender accent cobalt (top #5C94FF -> bottom #0050EF) as the accent for
    spinners, the click ripple, badges, the pin core and the crosshair hub;
  * sharp, aggressive silhouettes: long pointer, comet-ring busy spinner,
    slim precision crosshair, tapered resize arrows;
  * `hand` is no longer an anatomical hand: it is a compact glass pointer with
    a cobalt click-ripple ring, so it can never read as an offensive gesture.

The 32x32 design grid and hotspots are unchanged (must match
CursorService::stateSpecs()).  Artwork is scaled 0.88 around each state's
hotspot so the whole set stays a little smaller than the original.

Outputs to assets/cursors/:
  arrow.cur ibeam.cur wait.ani appstarting.ani cross.cur up.cur hand.cur
  no.cur sizeall.cur sizens.cur sizewe.cur sizenwse.cur sizenesw.cur help.cur
  pin.cur person.cur
  preview/*.png
"""
from __future__ import annotations

import math
import os
import struct

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "assets", "cursors")
PREVIEW_DIR = os.path.join(OUT_DIR, "preview")

SS = 4  # supersampling factor
OUTLINE = 0.95  # thin edge thickness in 32px design units
SHRINK = 0.88  # scale artwork about each state's hotspot

# Deep indigo edge: high contrast on both light and dark desktops without
# reading as a heavy black comic outline.
EDGE = (6, 9, 26, 246)
RED_EDGE = (96, 8, 16, 242)

# Glass body: translucent white at the top fading into a cool cobalt tint.
GLASS_TOP = (255, 255, 255, 236)
GLASS_BOTTOM = (172, 202, 255, 182)
GLASS_ACCENT_TOP = (242, 247, 255, 234)
GLASS_ACCENT_BOTTOM = (126, 170, 255, 196)

# Tender accent cobalt (#0050EF family), slightly translucent.
ACCENT_TOP = (108, 160, 255, 240)
ACCENT_BOTTOM = (0, 80, 239, 222)

# Prohibition red.
NO_TOP = (255, 108, 96, 242)
NO_BOTTOM = (224, 38, 42, 214)

_grad_cache: dict = {}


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
    ImageDraw.Draw(mask).line(_scaled(pts, size), fill=fill,
                             width=max(1, int(round(width * k))), joint="curve")


def rounded_rect(mask, box, radius, size, fill=255):
    k = size * SS / 32.0
    ImageDraw.Draw(mask).rounded_rectangle(
        [box[0] * k, box[1] * k, box[2] * k, box[3] * k],
        radius=radius * k, fill=fill)


def capsule(mask, p0, p1, width, size, fill=255):
    k = size * SS / 32.0
    w = max(1, int(round(width * k)))
    x0, y0 = p0[0] * k, p0[1] * k
    x1, y1 = p1[0] * k, p1[1] * k
    d = ImageDraw.Draw(mask)
    d.line([(x0, y0), (x1, y1)], fill=fill, width=w)
    r = w / 2.0
    d.ellipse([x0 - r, y0 - r, x0 + r, y0 + r], fill=fill)
    d.ellipse([x1 - r, y1 - r, x1 + r, y1 + r], fill=fill)


def _outline_kernel(size, outline):
    outline_px = max(1, int(round(outline * SS * size / 32.0)))
    k = outline_px * 2 + 1
    return k if k % 2 == 1 else k + 1


def _font(px):
    for name in ("segoeuib.ttf", "arialbd.ttf"):
        try:
            return ImageFont.truetype(name, max(1, int(round(px))))
        except Exception:
            continue
    return ImageFont.load_default()


def _shrink_mask(mask, size, shrink, pivot):
    if shrink == 1.0:
        return mask
    k = size * SS / 32.0
    px, py = pivot[0] * k, pivot[1] * k
    inv = 1.0 / shrink
    return mask.transform(mask.size, Image.AFFINE,
                          (inv, 0, px * (1.0 - inv), 0, inv, py * (1.0 - inv)),
                          resample=Image.BICUBIC)


def _gradient(size, top, bottom):
    key = (size, top, bottom)
    if key in _grad_cache:
        return _grad_cache[key]
    w = size * SS
    rows = []
    for y in range(w):
        t = y / max(1, w - 1)
        r = round(top[0] + (bottom[0] - top[0]) * t)
        g = round(top[1] + (bottom[1] - top[1]) * t)
        b = round(top[2] + (bottom[2] - top[2]) * t)
        a = round(top[3] + (bottom[3] - top[3]) * t)
        rows.append(bytes((r, g, b, a)) * w)
    img = Image.frombytes("RGBA", (w, w), b"".join(rows))
    _grad_cache[key] = img
    return img


def paint_layer(canvas, mask, size, top, bottom, edge=EDGE, outline=OUTLINE,
                pivot=(16.0, 16.0), shrink=SHRINK):
    """Paint one shape: thin edge underneath, translucent gradient fill on top."""
    if shrink != 1.0:
        mask = _shrink_mask(mask, size, shrink, pivot)
    if edge is not None and outline > 0.0:
        k = _outline_kernel(size, outline)
        dilated = mask.filter(ImageFilter.MaxFilter(k))
        ring = ImageChops.subtract(dilated, mask)
        edge_layer = Image.new("RGBA", mask.size, edge[:3] + (0,))
        edge_layer.putalpha(ImageChops.multiply(ring, Image.new("L", mask.size, edge[3])))
        canvas = Image.alpha_composite(canvas, edge_layer)
    grad = _gradient(size, top, bottom)
    fill = grad.copy()
    fill.putalpha(ImageChops.multiply(mask, grad.getchannel("A")))
    return Image.alpha_composite(canvas, fill)


def paint_arc(canvas, size, cx, cy, radius, width, start_deg, sweep_deg,
              color_head, color_tail, alpha_head=240, alpha_tail=18,
              pivot=(16.0, 16.0), shrink=SHRINK, segments=18):
    """Tapered comet arc: head is bright, tail fades out (spinner)."""
    k = size * SS / 32.0
    cx = pivot[0] + (cx - pivot[0]) * shrink
    cy = pivot[1] + (cy - pivot[1]) * shrink
    r = radius * shrink
    w = max(1, int(round(width * shrink * k)))
    box = [(cx - r) * k, (cy - r) * k, (cx + r) * k, (cy + r) * k]
    layer = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    for i in range(segments):
        t0 = i / segments
        t1 = (i + 1) / segments
        a0 = start_deg + sweep_deg * t0
        a1 = start_deg + sweep_deg * t1 + 0.35  # tiny overlap hides seams
        t = (t0 + t1) / 2.0
        col = tuple(round(color_head[j] + (color_tail[j] - color_head[j]) * t)
                    for j in range(3))
        a = round(alpha_head + (alpha_tail - alpha_head) * t)
        d.arc(box, a0, a1, fill=col + (a,), width=w)
    return Image.alpha_composite(canvas, layer)


def paint_text(canvas, size, text, x, y, font_size, color, pivot=(16.0, 16.0),
               shrink=SHRINK):
    k = size * SS / 32.0
    x = pivot[0] + (x - pivot[0]) * shrink
    y = pivot[1] + (y - pivot[1]) * shrink
    draw = ImageDraw.Draw(canvas)
    font = _font(font_size * shrink * k)
    draw.text((x * k, y * k), text, fill=color, font=font, anchor="mm")
    return canvas


def base_arrow(size, scale=1.0, ox=0.0, oy=0.0):
    """Long, sharp glass pointer. Tip at (2.8, 2.2) on the 32 grid."""
    base = [(2.8, 2.2), (2.8, 21.8), (8.0, 17.4), (11.8, 27.0),
            (16.0, 25.0), (12.2, 15.6), (19.6, 15.6)]
    pts = [(2.8 + (x - 2.8) * scale + ox, 2.2 + (y - 2.2) * scale + oy)
           for x, y in base]
    m = new_mask(size)
    poly(m, pts, size)
    return m


def double_arrow(size, vertical=False, horizontal=False, diagonal=None,
                 head_half=6.0, head=6.6):
    """Tender move/resize glyph: slim 2.0 shaft with sharp triangular heads."""
    m = new_mask(size)
    overlap = 1.3
    if vertical:
        line(m, [(16, 2.2 + head - overlap), (16, 29.8 - head + overlap)], 2.0, size)
        poly(m, [(16, 2.2), (16 - head_half, 2.2 + head), (16 + head_half, 2.2 + head)], size)
        poly(m, [(16, 29.8), (16 - head_half, 29.8 - head), (16 + head_half, 29.8 - head)], size)
    if horizontal:
        line(m, [(2.2 + head - overlap, 16), (29.8 - head + overlap, 16)], 2.0, size)
        poly(m, [(2.2, 16), (2.2 + head, 16 - head_half), (2.2 + head, 16 + head_half)], size)
        poly(m, [(29.8, 16), (29.8 - head, 16 - head_half), (29.8 - head, 16 + head_half)], size)
    if diagonal == "nwse":
        line(m, [(7.0, 7.0), (25.0, 25.0)], 2.0, size)
        poly(m, [(2.6, 2.6), (12.6, 4.6), (4.6, 12.6)], size)
        poly(m, [(29.4, 29.4), (19.4, 27.4), (27.4, 19.4)], size)
    elif diagonal == "nesw":
        line(m, [(25.0, 7.0), (7.0, 25.0)], 2.0, size)
        poly(m, [(29.4, 2.6), (27.4, 12.6), (19.4, 4.6)], size)
        poly(m, [(2.6, 29.4), (4.6, 19.4), (12.6, 27.4)], size)
    return m


def ring_mask(size, cx, cy, r_out, r_in):
    m = new_mask(size)
    ellipse(m, (cx - r_out, cy - r_out, cx + r_out, cy + r_out), size)
    ellipse(m, (cx - r_in, cy - r_in, cx + r_in, cy + r_in), size, fill=0)
    return m


def draw_state(state: str, size: int, frame: int = 0, frames: int = 1) -> Image.Image:
    """Return RGBA image for a state at a given pixel size."""
    canvas = Image.new("RGBA", (size * SS, size * SS), (0, 0, 0, 0))

    if state == "arrow":
        canvas = paint_layer(canvas, base_arrow(size), size, GLASS_TOP, GLASS_BOTTOM,
                             pivot=(2.0, 2.0))
    elif state == "ibeam":
        m = new_mask(size)
        rounded_rect(m, (14.85, 5.0, 17.15, 27.0), 0.9, size)
        rounded_rect(m, (9.0, 4.2, 23.0, 6.7), 1.1, size)
        rounded_rect(m, (9.0, 25.3, 23.0, 27.8), 1.1, size)
        canvas = paint_layer(canvas, m, size, GLASS_TOP, GLASS_BOTTOM)
    elif state == "cross":
        arms = new_mask(size)
        line(arms, [(16, 3.6), (16, 12.2)], 2.2, size)
        line(arms, [(16, 19.8), (16, 28.4)], 2.2, size)
        line(arms, [(3.6, 16), (12.2, 16)], 2.2, size)
        line(arms, [(19.8, 16), (28.4, 16)], 2.2, size)
        canvas = paint_layer(canvas, arms, size, GLASS_TOP, GLASS_BOTTOM)
        hub = new_mask(size)
        poly(hub, [(16, 12.2), (19.8, 16), (16, 19.8), (12.2, 16)], size)
        canvas = paint_layer(canvas, hub, size, ACCENT_TOP, ACCENT_BOTTOM, outline=0.65)
    elif state == "up":
        m = new_mask(size)
        poly(m, [(16, 2.0), (28.0, 14.6), (20.2, 14.6), (20.2, 29.0),
                 (11.8, 29.0), (11.8, 14.6), (4.0, 14.6)], size)
        canvas = paint_layer(canvas, m, size, GLASS_TOP, GLASS_ACCENT_BOTTOM, pivot=(16.0, 3.0))
    elif state == "hand":
        # Compact glass pointer + cobalt click-ripple ring (no anatomical hand).
        am = base_arrow(size, scale=0.78, ox=10.2, oy=0.8)
        canvas = paint_layer(canvas, am, size, GLASS_TOP, GLASS_ACCENT_BOTTOM,
                             pivot=(13.0, 3.0))
        ring = ring_mask(size, 8.0, 22.2, 5.4, 3.2)
        canvas = paint_layer(canvas, ring, size, ACCENT_TOP, ACCENT_BOTTOM,
                             pivot=(13.0, 3.0), outline=0.7)
        dot = new_mask(size)
        ellipse(dot, (6.5, 20.7, 9.5, 23.7), size)
        canvas = paint_layer(canvas, dot, size, GLASS_TOP, GLASS_BOTTOM,
                             pivot=(13.0, 3.0), outline=0.65)
    elif state == "no":
        disc = new_mask(size)
        ellipse(disc, (6.4, 6.4, 25.6, 25.6), size)
        canvas = paint_layer(canvas, disc, size, (255, 96, 86, 46), (255, 70, 70, 34),
                             edge=None)
        ring = ring_mask(size, 16.0, 16.0, 9.6, 6.9)
        line(ring, [(10.5, 10.5), (21.5, 21.5)], 2.6, size)
        canvas = paint_layer(canvas, ring, size, NO_TOP, NO_BOTTOM, edge=RED_EDGE)
    elif state == "wait":
        track = ring_mask(size, 16.0, 16.0, 7.6, 5.8)
        canvas = paint_layer(canvas, track, size, (255, 255, 255, 78), (130, 170, 255, 46),
                             edge=None)
        start = -90.0 + (frame / frames) * 360.0
        canvas = paint_arc(canvas, size, 16.0, 16.0, 7.4, 3.2, start, 280.0,
                           (196, 224, 255), (0, 72, 232), alpha_head=255,
                           alpha_tail=175, pivot=(16.0, 16.0))
    elif state == "appstarting":
        am = base_arrow(size, scale=0.88)
        canvas = paint_layer(canvas, am, size, GLASS_TOP, GLASS_BOTTOM, pivot=(2.0, 2.0))
        start = -90.0 + (frame / frames) * 360.0
        track = ring_mask(size, 22.4, 22.4, 4.4, 3.0)
        canvas = paint_layer(canvas, track, size, (255, 255, 255, 76), (130, 170, 255, 44),
                             edge=None, pivot=(2.0, 2.0))
        canvas = paint_arc(canvas, size, 22.4, 22.4, 4.2, 2.3, start, 280.0,
                           (196, 224, 255), (0, 72, 232), alpha_head=255,
                           alpha_tail=175, pivot=(2.0, 2.0))
    elif state == "sizeall":
        m = double_arrow(size, vertical=True, horizontal=True, head_half=4.2, head=5.4)
        canvas = paint_layer(canvas, m, size, GLASS_TOP, GLASS_ACCENT_BOTTOM)
        hub = new_mask(size)
        ellipse(hub, (14.4, 14.4, 17.6, 17.6), size)
        canvas = paint_layer(canvas, hub, size, ACCENT_TOP, ACCENT_BOTTOM, outline=0.6)
    elif state == "sizens":
        canvas = paint_layer(canvas, double_arrow(size, vertical=True), size,
                             GLASS_TOP, GLASS_ACCENT_BOTTOM)
    elif state == "sizewe":
        canvas = paint_layer(canvas, double_arrow(size, horizontal=True), size,
                             GLASS_TOP, GLASS_ACCENT_BOTTOM)
    elif state == "sizenwse":
        canvas = paint_layer(canvas, double_arrow(size, diagonal="nwse"), size,
                             GLASS_TOP, GLASS_ACCENT_BOTTOM)
    elif state == "sizenesw":
        canvas = paint_layer(canvas, double_arrow(size, diagonal="nesw"), size,
                             GLASS_TOP, GLASS_ACCENT_BOTTOM)
    elif state == "pin":
        body = new_mask(size)
        ellipse(body, (8.2, 3.2, 24.2, 19.2), size)
        poly(body, [(8.8, 13.4), (23.6, 13.4), (16.0, 29.2)], size)
        canvas = paint_layer(canvas, body, size, GLASS_TOP, GLASS_ACCENT_BOTTOM,
                             pivot=(16.0, 28.0))
        core = new_mask(size)
        ellipse(core, (12.6, 7.6, 19.8, 14.8), size)
        canvas = paint_layer(canvas, core, size, ACCENT_TOP, ACCENT_BOTTOM,
                             pivot=(16.0, 28.0), outline=0.65)
    elif state == "person":
        shoulders = new_mask(size)
        rounded_rect(shoulders, (5.2, 18.2, 26.8, 30.8), 6.2, size)
        canvas = paint_layer(canvas, shoulders, size, GLASS_TOP, GLASS_ACCENT_BOTTOM)
        head = new_mask(size)
        ellipse(head, (10.5, 3.6, 21.5, 14.6), size)
        canvas = paint_layer(canvas, head, size, GLASS_TOP, GLASS_BOTTOM)
    elif state == "help":
        am = base_arrow(size, scale=0.84)
        canvas = paint_layer(canvas, am, size, GLASS_TOP, GLASS_BOTTOM, pivot=(2.0, 2.0))
        bm = new_mask(size)
        ellipse(bm, (16.3, 16.3, 30.3, 30.3), size)
        canvas = paint_layer(canvas, bm, size, ACCENT_TOP, ACCENT_BOTTOM, pivot=(2.0, 2.0))
        canvas = paint_text(canvas, size, "?", 23.3, 23.2, 12.5, (255, 255, 255, 248),
                            pivot=(2.0, 2.0))
    else:
        raise ValueError(state)

    return canvas.resize((size, size), Image.LANCZOS)


# state -> hotspot in 32x32 space (must match CursorService::stateSpecs()).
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
