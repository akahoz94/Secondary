#!/usr/bin/env python3
"""Generate the Secondary app icon (multi-size .ico + 256 px preview .png).

Pure numpy drawing: no external image libraries. The mark is a dark rounded tile with
two overlapping display panels (main screen + secondary screen) and three coloured
widget blocks, so it stays readable from 16 px in the tray up to 256 px in Explorer.

Usage: python scripts/generate-app-icon.py
Outputs:
  src/Secondary.App/Assets/app.ico
  src/Secondary.App/Assets/app.png
  src/Secondary.Linux/Assets/secondary.png
"""
import os
import struct
import zlib

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
S = 1024  # master canvas


def srgb(hex_color, alpha=1.0):
    hex_color = hex_color.lstrip("#")
    r, g, b = (int(hex_color[i:i + 2], 16) / 255.0 for i in (0, 2, 4))
    return np.array([r, g, b, alpha], dtype=np.float64)


def over(dst, src):
    """Alpha-composite straight-alpha src over dst (both HxWx4, 0..1)."""
    sa = src[..., 3:4]
    da = dst[..., 3:4]
    out_a = sa + da * (1 - sa)
    out_rgb = (src[..., :3] * sa + dst[..., :3] * da * (1 - sa)) / np.maximum(out_a, 1e-6)
    return np.concatenate([out_rgb, out_a], axis=-1)


def rounded_rect_sdf(x, y, x0, y0, x1, y1, radius):
    cx, cy = (x0 + x1) / 2.0, (y0 + y1) / 2.0
    hx, hy = (x1 - x0) / 2.0 - radius, (y1 - y0) / 2.0 - radius
    dx = np.abs(x - cx) - hx
    dy = np.abs(y - cy) - hy
    outside = np.sqrt(np.maximum(dx, 0) ** 2 + np.maximum(dy, 0) ** 2)
    inside = np.minimum(np.maximum(dx, dy), 0)
    return outside + inside - radius


def coverage(sdf, feather=1.0):
    """Anti-aliased coverage from a signed distance (negative inside)."""
    return np.clip(0.5 - sdf / feather, 0.0, 1.0)


def fill(mask, color):
    layer = np.zeros((S, S, 4), dtype=np.float64)
    layer[..., :3] = color[:3]
    layer[..., 3] = color[3] * mask
    return layer


def vertical_gradient(c0, c1, y0, y1):
    t = np.clip((np.arange(S)[:, None] - y0) / max(1, (y1 - y0)), 0.0, 1.0)
    t = np.broadcast_to(t, (S, S))[..., None]
    return c0 * (1 - t) + c1 * t


def main():
    ys, xs = np.mgrid[0:S, 0:S].astype(np.float64) + 0.5
    canvas = np.zeros((S, S, 4), dtype=np.float64)

    # --- app tile: rounded square, deep navy with a teal glow bottom-right ---
    tile_sdf = rounded_rect_sdf(xs, ys, 56, 56, 968, 968, 232)
    tile_mask = coverage(tile_sdf)
    base = vertical_gradient(srgb("#2E4354"), srgb("#141E29"), 56, 968)
    # radial teal glow
    gx, gy = 790.0, 800.0
    dist = np.sqrt((xs - gx) ** 2 + (ys - gy) ** 2) / 560.0
    glow = np.clip(1.0 - dist, 0.0, 1.0) ** 2 * 0.55
    glow_rgb = srgb("#5FB8AE")[:3]
    base[..., :3] = base[..., :3] * (1 - glow[..., None]) + glow_rgb * glow[..., None]
    base[..., 3] = 1.0
    tile_layer = base.copy()
    tile_layer[..., 3] = tile_mask
    canvas = tile_layer

    # inner highlight rim
    rim_mask = coverage(np.abs(tile_sdf + 10) - 3.0, 1.5) * tile_mask
    canvas = over(canvas, fill(rim_mask, srgb("#FFFFFF", 0.16)))

    # --- back panel (secondary display, offset up-right) ---
    back_sdf = rounded_rect_sdf(xs, ys, 420, 196, 872, 640, 84)
    back_mask = coverage(back_sdf)
    back_col = vertical_gradient(srgb("#8FE0D2"), srgb("#4C9BA6"), 196, 640)
    back_col[..., 3] = 1.0
    back_layer = back_col.copy()
    back_layer[..., 3] = back_mask
    canvas = over(canvas, back_layer)

    # --- shadow under front panel ---
    shadow_sdf = rounded_rect_sdf(xs, ys, 178, 344, 760, 820, 92)
    shadow_mask = coverage(shadow_sdf, 28.0) * 0.55
    canvas = over(canvas, fill(shadow_mask, srgb("#000000", 1.0)))

    # --- front panel (main display) ---
    front_sdf = rounded_rect_sdf(xs, ys, 168, 316, 752, 800, 92)
    front_mask = coverage(front_sdf)
    front_col = vertical_gradient(srgb("#FAFCFD"), srgb("#DCE7EC"), 316, 800)
    front_col[..., 3] = 1.0
    front_layer = front_col.copy()
    front_layer[..., 3] = front_mask
    canvas = over(canvas, front_layer)

    # --- widget blocks inside the front panel ---
    blocks = [
        (232, 384, 420, 732, 30, "#2F9E8F", "#57C4B4"),  # tall left widget
        (456, 384, 688, 528, 30, "#E39A4B", "#F2B56F"),  # top-right widget
        (456, 562, 688, 732, 30, "#5578D4", "#7C9AE8"),  # bottom-right widget
    ]
    for (x0, y0, x1, y1, r, top, bottom) in blocks:
        sdf = rounded_rect_sdf(xs, ys, x0, y0, x1, y1, r)
        mask = coverage(sdf)
        grad = vertical_gradient(srgb(top), srgb(bottom), y0, y1)
        grad[..., 3] = mask
        canvas = over(canvas, grad)

    # --- downsample to icon sizes ---
    def resize(img, size):
        if size == S:
            return img
        # Resample in premultiplied alpha so transparent corners never bleed dark fringes.
        premult = img.copy()
        premult[..., :3] *= premult[..., 3:4]
        step = S / size
        idx = np.arange(S, dtype=np.float64)

        def weights(i):
            lo, hi = i * step, (i + 1) * step
            w = np.clip(np.minimum(idx + 1, hi) - np.maximum(idx, lo), 0.0, 1.0)
            return w / w.sum()

        rows = np.zeros((size, S, 4), dtype=np.float64)
        for i in range(size):
            rows[i] = np.tensordot(premult, weights(i), axes=([0], [0]))
        out = np.zeros((size, size, 4), dtype=np.float64)
        for j in range(size):
            out[:, j] = np.tensordot(rows, weights(j), axes=([1], [0]))
        alpha = out[..., 3:4]
        out[..., :3] = np.where(alpha > 1e-6, out[..., :3] / np.maximum(alpha, 1e-6), 0.0)
        return out

    def to_bytes(img):
        arr = np.clip(img, 0.0, 1.0)
        # un-premultiply is unnecessary: we kept straight alpha throughout
        rgba = (arr * 255.0 + 0.5).astype(np.uint8)
        return rgba

    def png_bytes(rgba):
        h, w, _ = rgba.shape
        raw = b"".join(b"\x00" + rgba[y].tobytes() for y in range(h))

        def chunk(tag, data):
            return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

        header = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
        return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")

    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    images = []
    for size in sizes:
        rgba = to_bytes(resize(canvas, size))
        images.append((size, png_bytes(rgba)))

    # --- write ICO (PNG-compressed entries, supported since Vista) ---
    header = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    entries = b""
    data = b""
    for size, blob in images:
        entries += struct.pack("<BBBBHHII", 0 if size >= 256 else size, 0 if size >= 256 else size, 0, 0, 1, 32, len(blob), offset)
        data += blob
        offset += len(blob)

    app_dir = os.path.join(ROOT, "src", "Secondary.App", "Assets")
    linux_dir = os.path.join(ROOT, "src", "Secondary.Linux", "Assets")
    os.makedirs(app_dir, exist_ok=True)
    os.makedirs(linux_dir, exist_ok=True)
    ico_path = os.path.join(app_dir, "app.ico")
    with open(ico_path, "wb") as f:
        f.write(header + entries + data)
    png_path = os.path.join(app_dir, "app.png")
    with open(png_path, "wb") as f:
        f.write(dict(images)[256])
    linux_png = os.path.join(linux_dir, "secondary.png")
    with open(linux_png, "wb") as f:
        f.write(dict(images)[256])
    print("wrote", ico_path, os.path.getsize(ico_path), "bytes")
    print("wrote", png_path)
    print("wrote", linux_png)


if __name__ == "__main__":
    main()
