#!/usr/bin/env python3
"""Draws app/ds4hub.ico (pure Python, no dependencies).

The icon is drawn as vector shapes at 4x supersampling and box-filtered down, so
edges stay smooth at every size. Each size is stored as a classic 32-bit BMP
entry (BGRA + AND mask), which every Windows version understands.
"""
import math, os, struct, sys

BG_TOP = (0x25, 0x36, 0x67)      # dark blue gradient
BG_BOT = (0x11, 0x1a, 0x33)
BORDER = (0x4a, 0x7b, 0xf0)
PAD = (0x1b, 0x2a, 0x52)
PAD_EDGE = (0x6f, 0x9c, 0xff)
BAR = (0x53, 0xb6, 0xff)
WHITE = (0xea, 0xf1, 0xff)
C_TRI = (0x35, 0xd0, 0x7a)       # triangle  - green
C_CIR = (0xff, 0x5a, 0x66)       # circle    - red
C_CRS = (0x4a, 0x9b, 0xff)       # cross     - blue
C_SQR = (0xff, 0x8f, 0xc7)       # square    - pink

def clamp(v, a=0.0, b=1.0): return a if v < a else b if v > b else v

class Canvas:
    def __init__(self, n):
        self.n = n
        self.px = [[(0.0, 0.0, 0.0, 0.0)] * n for _ in range(n)]

    def put(self, x, y, rgb, a):
        if a <= 0.0 or x < 0 or y < 0 or x >= self.n or y >= self.n: return
        r, g, b, oa = self.px[y][x]
        a = clamp(a)
        na = a + oa * (1.0 - a)
        if na <= 0.0: return
        nr = (rgb[0] * a + r * oa * (1.0 - a)) / na
        ng = (rgb[1] * a + g * oa * (1.0 - a)) / na
        nb = (rgb[2] * a + b * oa * (1.0 - a)) / na
        self.px[y][x] = (nr, ng, nb, na)

    def blend(self, x, y, rgb, a):
        if a <= 0.0 or x < 0 or y < 0 or x >= self.n or y >= self.n: return
        r, g, b, oa = self.px[y][x]
        a = clamp(a)
        nr = rgb[0] * a + r * (1.0 - a)
        ng = rgb[1] * a + g * (1.0 - a)
        nb = rgb[2] * a + b * (1.0 - a)
        self.px[y][x] = (nr, ng, nb, clamp(a + oa * (1.0 - a)))

    # ---- shapes in normalised [0,1] coordinates
    def rrect(self, x0, y0, x1, y1, rad, rgb, alpha=1.0, border=None, bw=0.0):
        for y in range(self.n):
            fy = (y + 0.5) / self.n
            for x in range(self.n):
                fx = (x + 0.5) / self.n
                cx = clamp(fx, x0 + rad, x1 - rad)
                cy = clamp(fy, y0 + rad, y1 - rad)
                d = math.hypot(fx - cx, fy - cy)
                if x0 <= fx <= x1 and y0 <= fy <= y1 and d <= rad:
                    if border and (d > rad - bw or fx < x0 + bw or fx > x1 - bw or fy < y0 + bw or fy > y1 - bw):
                        self.blend(x, y, border, alpha)
                    else:
                        self.blend(x, y, rgb, alpha)

    def circle(self, cx, cy, r, rgb, alpha=1.0):
        for y in range(self.n):
            fy = (y + 0.5) / self.n
            for x in range(self.n):
                fx = (x + 0.5) / self.n
                if math.hypot(fx - cx, fy - cy) <= r:
                    self.blend(x, y, rgb, alpha)

    def rect(self, x0, y0, x1, y1, rgb, alpha=1.0):
        for y in range(self.n):
            fy = (y + 0.5) / self.n
            if not (y0 <= fy <= y1): continue
            for x in range(self.n):
                fx = (x + 0.5) / self.n
                if x0 <= fx <= x1:
                    self.blend(x, y, rgb, alpha)

    def vgrad_rrect(self, x0, y0, x1, y1, rad, top, bot):
        for y in range(self.n):
            fy = (y + 0.5) / self.n
            t = clamp((fy - y0) / (y1 - y0))
            rgb = tuple(top[i] + (bot[i] - top[i]) * t for i in range(3))
            for x in range(self.n):
                fx = (x + 0.5) / self.n
                cx = clamp(fx, x0 + rad, x1 - rad)
                cy = clamp(fy, y0 + rad, y1 - rad)
                if x0 <= fx <= x1 and y0 <= fy <= y1 and math.hypot(fx - cx, fy - cy) <= rad:
                    self.blend(x, y, rgb, 1.0)

def draw(n):
    ss = n * 4
    c = Canvas(ss)
    # background tile
    c.vgrad_rrect(0.0, 0.0, 1.0, 1.0, 0.20, BG_TOP, BG_BOT)
    # light bar at the top, with a glow
    c.rrect(0.26, 0.13, 0.74, 0.215, 0.042, BAR)
    for i, a in ((0.06, 0.10), (0.10, 0.07), (0.14, 0.04)):
        c.rrect(0.24 - i * 0.3, 0.11, 0.76 + i * 0.3, 0.235 + i * 0.3, 0.06 + i * 0.2, BAR, a)
    # controller body: two grips + centre
    c.rrect(0.10, 0.38, 0.90, 0.72, 0.16, PAD, 1.0, PAD_EDGE, 0.022)
    c.circle(0.215, 0.80, 0.155, PAD)      # left grip
    c.circle(0.785, 0.80, 0.155, PAD)      # right grip
    c.rrect(0.10, 0.38, 0.90, 0.74, 0.16, PAD)  # redraw body over grip joins (flat fill)
    c.rrect(0.10, 0.38, 0.90, 0.72, 0.16, PAD, 0.0)
    # re-add the edge only on the top body outline
    c.rrect(0.10, 0.38, 0.90, 0.72, 0.16, PAD, 1.0, PAD_EDGE, 0.016)
    # d-pad
    c.rrect(0.255, 0.475, 0.355, 0.625, 0.02, WHITE)
    c.rrect(0.205, 0.52, 0.405, 0.58, 0.02, WHITE)
    # action buttons
    c.circle(0.70, 0.50, 0.050, C_TRI)
    c.circle(0.78, 0.555, 0.050, C_CIR)
    c.circle(0.70, 0.61, 0.050, C_CRS)
    c.circle(0.62, 0.555, 0.050, C_SQR)
    # downsample
    out = [[(0.0, 0.0, 0.0, 0.0)] * n for _ in range(n)]
    inv = 1.0 / (4 * 4)
    for y in range(n):
        for x in range(n):
            r = g = b = a = 0.0
            for dy in range(4):
                for dx in range(4):
                    pr, pg, pb, pa = c.px[y * 4 + dy][x * 4 + dx]
                    r += pr * pa; g += pg * pa; b += pb * pa; a += pa
            if a > 0:
                out[y][x] = (r / a, g / a, b / a, a * inv)
    return out

def ico_image(pixels):
    n = len(pixels)
    # BITMAPINFOHEADER (height doubled for XOR + AND mask)
    hdr = struct.pack('<IiiHHIIiiII', 40, n, n * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    rows = bytearray()
    mask = bytearray()
    for y in range(n - 1, -1, -1):
        line = bytearray()
        mline = bytearray()
        mbits = 0
        for x in range(n):
            r, g, b, a = pixels[y][x]
            line += struct.pack('<BBBB', int(b + 0.5), int(g + 0.5), int(r + 0.5), int(a * 255 + 0.5))
            if a < 0.5: mbits |= 1 << (7 - (x % 8))
            if x % 8 == 7:
                mline.append(mbits); mbits = 0
        if n % 8: mline.append(mbits)
        while len(mline) % 4: mline.append(0)
        rows += line
        mask += mline
    return hdr + bytes(rows) + bytes(mask)

def main(out):
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    images = []
    for s in sizes:
        pix = draw(s)
        # 256 is stored as PNG to keep the file small
        if s == 256:
            import zlib
            raw = b''
            for y in range(s):
                raw += b'\x00'
                for x in range(s):
                    r, g, b, a = pix[y][x]
                    raw += struct.pack('<BBBB', int(r + 0.5), int(g + 0.5), int(b + 0.5), int(a * 255 + 0.5))
            def chunk(t, d):
                c = t + d
                return struct.pack('>I', len(d)) + c + struct.pack('>I', zlib.crc32(c) & 0xffffffff)
            png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', s, s, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
            images.append((s, png))
        else:
            images.append((s, ico_image(pix)))
    header = struct.pack('<HHH', 0, 1, len(images))
    offset = 6 + 16 * len(images)
    dirs = b''
    data = b''
    for s, img in images:
        w = 0 if s == 256 else s
        dirs += struct.pack('<BBBBHHII', w, w, 0, 0, 1, 32, len(img), offset)
        data += img
        offset += len(img)
    with open(out, 'wb') as f:
        f.write(header + dirs + data)
    print('wrote', out, len(header + dirs + data), 'bytes')

if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', 'ds4hub.ico'))
