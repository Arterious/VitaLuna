#!/usr/bin/env python3
"""Renders the LiveArea artwork and the in-app splash.

* sce_sys/icon0.png: assets/logo.png on a white pebble.
* sce_sys/livearea/contents/bg.png and startup.png: assets/banner.jpg, fitted.
* data/splash.png: assets/banner.jpg at the Vita's 960x544, shown for 5 s at launch.

Usage: python3 tools/render_livearea.py   (needs Pillow and cairocffi)
"""
import io
import math
from pathlib import Path

import cairocffi as cairo
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parents[1]
LOGO = Image.open(ROOT / "assets/logo.png").convert("RGBA")
BG_TOP, BG_BOTTOM = (0x10, 0x0e, 0x1c), (0x2a, 0x1c, 0x4a)


def pebble_points(cx, cy, rx, ry, n=10):
    # Smooth stone: an ellipse with gentle, fixed radius variation and a slight tilt.
    wobble = [1.00, 1.04, 0.97, 1.02, 0.95, 1.03, 0.98, 1.05, 0.96, 1.01]
    tilt = math.radians(-8)
    pts = []
    for i in range(n):
        a = 2 * math.pi * i / n
        x, y = rx * wobble[i] * math.cos(a), ry * wobble[i] * math.sin(a)
        pts.append((cx + x * math.cos(tilt) - y * math.sin(tilt), cy + x * math.sin(tilt) + y * math.cos(tilt)))
    return pts


def trace_smooth(ctx, pts):
    # Closed Catmull-Rom spline through the points, drawn as cubic Beziers.
    n = len(pts)
    ctx.move_to(*pts[0])
    for i in range(n):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[(i + 1) % n], pts[(i + 2) % n]
        c1 = (p1[0] + (p2[0] - p0[0]) / 6, p1[1] + (p2[1] - p0[1]) / 6)
        c2 = (p2[0] - (p3[0] - p1[0]) / 6, p2[1] - (p3[1] - p1[1]) / 6)
        ctx.curve_to(*c1, *c2, *p2)
    ctx.close_path()


def to_pil(surface):
    buf = io.BytesIO()
    surface.write_to_png(buf)
    buf.seek(0)
    return Image.open(buf).convert("RGBA")


def background(w, h):
    s = cairo.ImageSurface(cairo.FORMAT_ARGB32, w, h)
    c = cairo.Context(s)
    g = cairo.LinearGradient(0, 0, 0, h)
    g.add_color_stop_rgb(0, *[v / 255 for v in BG_TOP])
    g.add_color_stop_rgb(1, *[v / 255 for v in BG_BOTTOM])
    c.set_source(g)
    c.paint()
    return to_pil(s)


def pebble_layer(w, h, cx, cy, rx, ry):
    """White pebble with soft shading and a drop shadow, as an RGBA layer."""
    pts = pebble_points(cx, cy, rx, ry)
    # Shadow
    sh = cairo.ImageSurface(cairo.FORMAT_ARGB32, w, h)
    c = cairo.Context(sh)
    trace_smooth(c, [(x, y + ry * 0.07) for x, y in pts])
    c.set_source_rgba(0, 0, 0, 0.55)
    c.fill()
    shadow = to_pil(sh).filter(ImageFilter.GaussianBlur(max(2, rx * 0.06)))
    # Stone
    st = cairo.ImageSurface(cairo.FORMAT_ARGB32, w, h)
    c = cairo.Context(st)
    trace_smooth(c, pts)
    g = cairo.RadialGradient(cx - rx * 0.35, cy - ry * 0.45, rx * 0.05, cx, cy, max(rx, ry) * 1.15)
    g.add_color_stop_rgb(0.0, 1.0, 1.0, 1.0)
    g.add_color_stop_rgb(0.55, 0.97, 0.97, 0.98)
    g.add_color_stop_rgb(1.0, 0.84, 0.83, 0.88)
    c.set_source(g)
    c.fill_preserve()
    c.set_source_rgba(1, 1, 1, 0.6)
    c.set_line_width(max(1.0, rx * 0.012))
    c.stroke()
    stone = to_pil(st)
    layer = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    layer.alpha_composite(shadow)
    layer.alpha_composite(stone)
    return layer


def place_logo(img, cx, cy, size):
    lw, lh = LOGO.size
    scale = size / max(lw, lh)
    logo = LOGO.resize((round(lw * scale), round(lh * scale)), Image.LANCZOS)
    img.alpha_composite(logo, (round(cx - logo.width / 2), round(cy - logo.height / 2)))


def compose(w, h, cx, cy, rx, ry, logo_size, ss=4):
    W, H = w * ss, h * ss
    img = background(W, H)
    img.alpha_composite(pebble_layer(W, H, cx * ss, cy * ss, rx * ss, ry * ss))
    place_logo(img, cx * ss, cy * ss, logo_size * ss)
    return img.resize((w, h), Image.LANCZOS)


def text(img, x, y, s, px):
    surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, img.width, img.height)
    c = cairo.Context(surf)
    c.select_font_face("DejaVu Sans", cairo.FONT_SLANT_NORMAL, cairo.FONT_WEIGHT_BOLD)
    c.set_font_size(px)
    c.set_source_rgb(0.94, 0.94, 0.97)
    c.move_to(x, y)
    c.show_text(s)
    img.alpha_composite(to_pil(surf))


def save(img, rel):
    # LiveArea images must be 8-bit; quantise to a 256 colour palette like the originals.
    out = img.convert("RGB").quantize(colors=256, method=Image.MEDIANCUT, dither=Image.FLOYDSTEINBERG)
    out.save(ROOT / rel)
    print("wrote", rel, out.size)


def banner_fit(w, h):
    """Banner scaled to fit w x h without cropping, padded with its own background colour."""
    banner = Image.open(ROOT / "assets/banner.jpg").convert("RGB")
    fill = banner.getpixel((2, 2))
    scale = min(w / banner.width, h / banner.height)
    scaled = banner.resize((round(banner.width * scale), round(banner.height * scale)), Image.LANCZOS)
    out = Image.new("RGB", (w, h), fill)
    out.paste(scaled, ((w - scaled.width) // 2, (h - scaled.height) // 2))
    return out.convert("RGBA")


if __name__ == "__main__":
    # Icon: the system masks it to a circle, so the pebble sits well inside.
    save(compose(128, 128, 64, 63, 52, 44, 62), "sce_sys/icon0.png")
    save(banner_fit(840, 500), "sce_sys/livearea/contents/bg.png")
    save(banner_fit(280, 158), "sce_sys/livearea/contents/startup.png")
    # Splash keeps full colour depth; it is loaded by the app, not the LiveArea.
    banner_fit(960, 544).convert("RGB").save(ROOT / "data/splash.png")
    print("wrote data/splash.png (960, 544)")
