#!/usr/bin/env python3
"""Generate Tender's custom Windows cursor set (.cur / .ani).

Design grid is 32x32 (hotspots are given in that space).  Every icon is
white fill + black outline so it stays readable on light and dark
backgrounds.  The set follows Tender's flat, geometric language:

  * sharp 45-degree arrowheads and a uniform 2.2 shaft for move/resize;
  * a blocky pointing hand (index + thumb + three folded knuckle bumps)
    drawn as layered shapes so the finger outlines stay crisp at 32px;
  * Tender's five-dot ProgressRing as the busy spinner and as the
    mini companion of appstarting;
  * a geometric crosshair, ring-slash, location pin and person glyph.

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
OUTLINE = 1.4  # black outline thickness in 32px design units
# Uniformly shrink the artwork around each state's hotspot so the whole set
# sits a little smaller on screen than the previous revision.
SHRINK = 0.88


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
    """Round-capped bar from p0 to p1 (design units)."""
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
    # Destination -> source mapping: src = pivot + (dst - pivot) / shrink.
    return mask.transform(mask.size, Image.AFFINE,
                          (inv, 0, px * (1.0 - inv), 0, inv, py * (1.0 - inv)),
                          resample=Image.BICUBIC)


def render_layers(size, layers, inks=None, outline=OUTLINE, pivot=(16.0, 16.0),
                  shrink=SHRINK):
    """Paint ordered mask layers (black outline + white fill), optional black
    ink on top, then downsample.  Later layers paint over earlier ones, so the
    outline of an overlapping layer doubles as an internal separation line.
    Every layer and ink position is scaled by `shrink` about `pivot`."""
    canvas = Image.new("RGBA", (size * SS, size * SS), (0, 0, 0, 0))
    k = _outline_kernel(size, outline)
    for mask in layers:
        mask = _shrink_mask(mask, size, shrink, pivot)
        dilated = mask.filter(ImageFilter.MaxFilter(k))
        black = Image.new("RGBA", mask.size, (0, 0, 0, 0))
        black.putalpha(dilated)
        white = Image.new("RGBA", mask.size, (255, 255, 255, 0))
        white.putalpha(mask)
        canvas = Image.alpha_composite(canvas, black)
        canvas = Image.alpha_composite(canvas, white)
    if inks:
        kk = size * SS / 32.0
        draw = ImageDraw.Draw(canvas)
        for kind, payload in inks:
            if kind == "text":
                text, (x, y), font_size = payload
                x = pivot[0] + (x - pivot[0]) * shrink
                y = pivot[1] + (y - pivot[1]) * shrink
                font = _font(font_size * shrink * kk)
                draw.text((x * kk, y * kk), text, fill=(0, 0, 0, 255), font=font, anchor="mm")
    return canvas.resize((size, size), Image.LANCZOS)


def arrow_mask(size, scale=1.0, ox=0.0, oy=0.0):
    # Classic pointer with a clean notch; tip at (3, 2.5) on the 32 grid.
    base = [(3.0, 2.5), (3.0, 22.5), (8.2, 18.2), (12.2, 27.2),
            (16.4, 25.3), (12.4, 16.2), (19.8, 16.2)]
    pts = [(3.0 + (x - 3.0) * scale + ox, 2.5 + (y - 2.5) * scale + oy) for x, y in base]
    m = new_mask(size)
    poly(m, pts, size)
    return m


def dot_ring_mask(size, angle_deg=0.0, radius=7.0, dot_r=2.1, count=5,
                  ox=0.0, oy=0.0, chase_frame=None, frames=None):
    """Tender ProgressRing: five dots chasing a size wave around a ring."""
    m = new_mask(size)
    for i in range(count):
        a = math.radians(angle_deg + i * 360.0 / count)
        r = dot_r
        if chase_frame is not None and frames:
            phase = (chase_frame / frames * count + i) % count
            r = dot_r * (0.74 + 0.52 * (0.5 + 0.5 * math.cos(2 * math.pi * phase / count)))
        cx = 16.0 + ox + math.cos(a) * radius
        cy = 16.0 + oy + math.sin(a) * radius
        ellipse(m, (cx - r, cy - r, cx + r, cy + r), size)
    return m


def double_arrow(size, vertical=False, horizontal=False, diagonal=None,
                 head_half=6.0, head=6.6):
    """Tender move/resize glyph: 2.2 shaft with crisp triangular heads."""
    m = new_mask(size)
    overlap = 1.4  # shaft tucks into the head base so no seam shows
    if vertical:
        line(m, [(16, 2.5 + head - overlap), (16, 29.5 - head + overlap)], 2.2, size)
        poly(m, [(16, 2.5), (16 - head_half, 2.5 + head), (16 + head_half, 2.5 + head)], size)
        poly(m, [(16, 29.5), (16 - head_half, 29.5 - head), (16 + head_half, 29.5 - head)], size)
    if horizontal:
        line(m, [(2.5 + head - overlap, 16), (29.5 - head + overlap, 16)], 2.2, size)
        poly(m, [(2.5, 16), (2.5 + head, 16 - head_half), (2.5 + head, 16 + head_half)], size)
        poly(m, [(29.5, 16), (29.5 - head, 16 - head_half), (29.5 - head, 16 + head_half)], size)
    if diagonal == "nwse":
        line(m, [(7.2, 7.2), (24.8, 24.8)], 2.2, size)
        poly(m, [(2.8, 2.8), (12.6, 4.8), (4.8, 12.6)], size)
        poly(m, [(29.2, 29.2), (19.4, 27.2), (27.2, 19.4)], size)
    elif diagonal == "nesw":
        line(m, [(24.8, 7.2), (7.2, 24.8)], 2.2, size)
        poly(m, [(29.2, 2.8), (27.2, 12.6), (19.4, 4.8)], size)
        poly(m, [(2.8, 29.2), (4.8, 19.4), (12.6, 27.2)], size)
    return m


def hand_layers(size):
    """Pointing hand: folded knuckles peeking above the palm, an index finger
    that merges into the palm, and a raised thumb on the left."""
    middle = new_mask(size)
    rounded_rect(middle, (14.4, 10.8, 18.2, 19.5), 1.9, size)
    ring = new_mask(size)
    rounded_rect(ring, (17.6, 12.4, 21.4, 20.0), 1.8, size)
    pinky = new_mask(size)
    rounded_rect(pinky, (20.8, 14.0, 24.6, 20.5), 1.6, size)

    palm = new_mask(size)
    rounded_rect(palm, (9.2, 15.8, 24.8, 28.2), 3.2, size)
    index = new_mask(size)
    rounded_rect(index, (10.8, 3.0, 15.2, 17.2), 2.2, size)
    base = ImageChops.lighter(palm, index)

    thumb = new_mask(size)
    capsule(thumb, (9.8, 19.6), (5.6, 14.4), 4.2, size)
    return [middle, ring, pinky, base, thumb]


def draw_state(state: str, size: int, frame: int = 0, frames: int = 1) -> Image.Image:
    """Return RGBA image for a state at a given pixel size."""
    if state == "arrow":
        return render_layers(size, [arrow_mask(size)], pivot=(2.0, 2.0))
    if state == "ibeam":
        m = new_mask(size)
        rounded_rect(m, (14.7, 5.5, 17.3, 26.5), 1.0, size)
        rounded_rect(m, (9.5, 4.5, 22.5, 7.0), 1.0, size)
        rounded_rect(m, (9.5, 25.0, 22.5, 27.5), 1.0, size)
        return render_layers(size, [m], pivot=(16.0, 16.0))
    if state == "cross":
        m = new_mask(size)
        line(m, [(16, 4.5), (16, 12.6)], 2.2, size)
        line(m, [(16, 19.4), (16, 27.5)], 2.2, size)
        line(m, [(4.5, 16), (12.6, 16)], 2.2, size)
        line(m, [(19.4, 16), (27.5, 16)], 2.2, size)
        rounded_rect(m, (13.6, 13.6, 18.4, 18.4), 0.9, size)
        return render_layers(size, [m], pivot=(16.0, 16.0))
    if state == "up":
        m = new_mask(size)
        poly(m, [(16, 2.5), (27.5, 14.5), (20.0, 14.5), (20.0, 28.5),
                 (12.0, 28.5), (12.0, 14.5), (4.5, 14.5)], size)
        return render_layers(size, [m], pivot=(16.0, 3.0))
    if state == "hand":
        return render_layers(size, hand_layers(size), pivot=(13.0, 3.0))
    if state == "no":
        m = new_mask(size)
        ellipse(m, (7.0, 7.0, 25.0, 25.0), size)
        ellipse(m, (10.0, 10.0, 22.0, 22.0), size, fill=0)
        line(m, [(10.9, 10.9), (21.1, 21.1)], 2.6, size)
        return render_layers(size, [m], pivot=(16.0, 16.0))
    if state == "wait":
        angle = -90.0 + (frame / frames) * 72.0
        m = dot_ring_mask(size, angle_deg=angle, radius=7.0, dot_r=2.1,
                          chase_frame=frame, frames=frames)
        return render_layers(size, [m], pivot=(16.0, 16.0))
    if state == "appstarting":
        am = arrow_mask(size, scale=0.82)
        angle = -90.0 + (frame / frames) * 72.0
        dm = dot_ring_mask(size, angle_deg=angle, radius=4.0, dot_r=1.15,
                           ox=6.5, oy=6.5, chase_frame=frame, frames=frames)
        return render_layers(size, [am, dm], pivot=(2.0, 2.0))
    if state == "sizeall":
        # Narrower heads than the axis-only arrows so the four heads do not
        # close up into a diamond around the shaft.
        return render_layers(size, [double_arrow(size, vertical=True, horizontal=True,
                                                 head_half=4.4, head=5.6)])
    if state == "sizens":
        return render_layers(size, [double_arrow(size, vertical=True)])
    if state == "sizewe":
        return render_layers(size, [double_arrow(size, horizontal=True)])
    if state == "sizenwse":
        return render_layers(size, [double_arrow(size, diagonal="nwse")])
    if state == "sizenesw":
        return render_layers(size, [double_arrow(size, diagonal="nesw")])
    if state == "pin":
        m = new_mask(size)
        ellipse(m, (8.0, 3.5, 24.0, 19.5), size)
        poly(m, [(8.8, 13.5), (23.2, 13.5), (16.0, 29.0)], size)
        ellipse(m, (12.6, 8.1, 19.4, 14.9), size, fill=0)
        return render_layers(size, [m], pivot=(16.0, 28.0))
    if state == "person":
        shoulders = new_mask(size)
        rounded_rect(shoulders, (5.5, 18.0, 26.5, 30.5), 6.0, size)
        head = new_mask(size)
        ellipse(head, (10.6, 4.0, 21.4, 14.8), size)
        return render_layers(size, [shoulders, head], pivot=(16.0, 16.0))
    if state == "help":
        am = arrow_mask(size, scale=0.84)
        bm = new_mask(size)
        ellipse(bm, (16.2, 16.2, 30.2, 30.2), size)
        return render_layers(size, [am, bm], pivot=(2.0, 2.0),
                             inks=[("text", ("?", (23.2, 23.2), 12.5))])
    raise ValueError(state)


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
