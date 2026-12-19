"""Generate assets/hpcontrol.ico (16, 32, 48, 256 PNG-in-ICO) using stdlib only."""
import math
import pathlib
import struct
import zlib


def clamp(v, lo=0.0, hi=1.0):
    return lo if v < lo else (hi if v > hi else v)


def blend(dst, src, a):
    a = clamp(a)
    if a <= 0.0:
        return dst
    dr, dg, db, da = dst
    sr, sg, sb = src
    # Straight alpha over
    oa = a + da * (1.0 - a)
    if oa <= 1e-6:
        return (0.0, 0.0, 0.0, 0.0)
    r = (sr * a + dr * da * (1.0 - a)) / oa
    g = (sg * a + dg * da * (1.0 - a)) / oa
    b = (sb * a + db * da * (1.0 - a)) / oa
    return (r, g, b, oa)


def sdf_rrect(px, py, x0, y0, x1, y1, rad):
    cx = (x0 + x1) * 0.5
    cy = (y0 + y1) * 0.5
    hx = (x1 - x0) * 0.5 - rad
    hy = (y1 - y0) * 0.5 - rad
    dx = abs(px - cx) - hx
    dy = abs(py - cy) - hy
    return math.hypot(max(dx, 0.0), max(dy, 0.0)) + min(max(dx, dy), 0.0) - rad


def sdf_circle(px, py, cx, cy, r):
    return math.hypot(px - cx, py - cy) - r


def cov(d, aa):
    return clamp(0.5 - d / aa)


def render(size):
    buf = bytearray(size * size * 4)
    aa = 1.15 / size

    bg_top = (66 / 255, 135 / 255, 1)
    bg_bot = (30 / 255, 87 / 255, 225 / 255)
    border_c = (0.72, 0.87, 1)
    white = (248.0 / 255.0, 250.0 / 255.0, 252.0 / 255.0)
    paper_out = (226.0 / 255.0, 232.0 / 255.0, 240.0 / 255.0)
    slot_dark = (0.08, 0.24, 0.65)
    line_c = (0.31, 0.53, 0.91)
    cmyk = [
        (6.0 / 255.0, 182.0 / 255.0, 212.0 / 255.0),    # Cyan #06b6d4
        (236.0 / 255.0, 72.0 / 255.0, 153.0 / 255.0),   # Magenta #ec4899
        (234.0 / 255.0, 179.0 / 255.0, 8.0 / 255.0),    # Yellow #eab308
        (148.0 / 255.0, 163.0 / 255.0, 184.0 / 255.0),  # Key/Slate #94a3b8
    ]

    for y in range(size):
        py = (y + 0.5) / size
        t = clamp(py)
        bg = (
            bg_top[0] * (1.0 - t) + bg_bot[0] * t,
            bg_top[1] * (1.0 - t) + bg_bot[1] * t,
            bg_top[2] * (1.0 - t) + bg_bot[2] * t,
        )
        for x in range(size):
            px = (x + 0.5) / size
            col = (0.0, 0.0, 0.0, 0.0)

            # Rounded tile in the navigation brand color
            d_tile = sdf_rrect(px, py, 0.04, 0.04, 0.96, 0.96, 0.22)
            col = blend(col, bg, cov(d_tile, aa))

            # Subtle inner rim highlight
            d_rim = abs(d_tile + 0.015) - 0.011
            col = blend(col, border_c, cov(d_rim, aa) * 0.28)

            # Top paper feed sheet
            d_top = sdf_rrect(px, py, 0.30, 0.16, 0.70, 0.40, 0.04)
            col = blend(col, paper_out, cov(d_top, aa))

            # Main printer body
            d_body = sdf_rrect(px, py, 0.17, 0.35, 0.83, 0.69, 0.08)
            col = blend(col, white, cov(d_body, aa))

            # Subtle body underside panel
            d_panel = sdf_rrect(px, py, 0.23, 0.55, 0.77, 0.66, 0.03)
            col = blend(col, slot_dark, cov(d_panel, aa))

            # Output paper tray
            d_out = sdf_rrect(px, py, 0.29, 0.58, 0.71, 0.83, 0.04)
            col = blend(col, white, cov(d_out, aa))

            # Two tiny text lines on output paper (visible cleanly >= 32px)
            if size >= 24:
                d_l1 = sdf_rrect(px, py, 0.36, 0.66, 0.64, 0.695, 0.015)
                d_l2 = sdf_rrect(px, py, 0.36, 0.73, 0.56, 0.765, 0.015)
                col = blend(col, line_c, cov(d_l1, aa) * 0.85)
                col = blend(col, line_c, cov(d_l2, aa) * 0.85)

            # 4 CMYK dots along the upper front of printer body
            dot_y = 0.455
            dot_r = 0.046 if size <= 24 else 0.042
            dot_xs = (0.315, 0.438, 0.562, 0.685)
            for dx, dc in zip(dot_xs, cmyk):
                d_dot = sdf_circle(px, py, dx, dot_y, dot_r)
                col = blend(col, dc, cov(d_dot, aa))

            idx = (y * size + x) * 4
            buf[idx + 0] = int(round(clamp(col[0]) * 255.0))
            buf[idx + 1] = int(round(clamp(col[1]) * 255.0))
            buf[idx + 2] = int(round(clamp(col[2]) * 255.0))
            buf[idx + 3] = int(round(clamp(col[3]) * 255.0))

    return bytes(buf)


def png_chunk(tag, data):
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def encode_png(size, rgba):
    raw = bytearray()
    stride = size * 4
    for y in range(size):
        raw.append(0)
        raw.extend(rgba[y * stride:(y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw), 9)
    return b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", ihdr) + png_chunk(b"IDAT", idat) + png_chunk(b"IEND", b"")


def write_ico(path, sizes=(16, 32, 48, 256)):
    images = [(s, encode_png(s, render(s))) for s in sizes]
    out = bytearray()
    out.extend(struct.pack("<HHH", 0, 1, len(images)))
    offset = 6 + 16 * len(images)
    for s, png in images:
        w = 0 if s >= 256 else s
        h = 0 if s >= 256 else s
        out.extend(struct.pack("<BBBBHHII", w, h, 0, 0, 1, 32, len(png), offset))
        offset += len(png)
    for _, png in images:
        out.extend(png)
    pathlib.Path(path).parent.mkdir(parents=True, exist_ok=True)
    pathlib.Path(path).write_bytes(bytes(out))


if __name__ == "__main__":
    dest = pathlib.Path(__file__).resolve().parent.parent / "assets" / "hpcontrol.ico"
    write_ico(dest)
    print(f"Wrote {dest} ({dest.stat().st_size} bytes)")
