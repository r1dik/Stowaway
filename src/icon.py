# Draws the program's icon: four cubbyholes, one of them lit.
import struct, zlib, sys
def png(n):
    s = 4; N = n * s; px = [[(0, 0, 0, 0)] * N for _ in range(N)]
    def rr(x0, y0, x1, y1, r, c):
        for y in range(int(y0), int(y1)):
            for x in range(int(x0), int(x1)):
                dx = max(x0 + r - x - .5, x + .5 - (x1 - r), 0); dy = max(y0 + r - y - .5, y + .5 - (y1 - r), 0)
                if dx * dx + dy * dy <= r * r: px[y][x] = c
    u = N / 32
    rr(1 * u, 1 * u, 31 * u, 31 * u, 7 * u, (0x1B, 0x20, 0x2C, 255))
    for x, y, c in ((5, 5, (0xA8, 0x89, 0xF5)), (17, 5, (0x3A, 0x43, 0x58)), (5, 17, (0x3A, 0x43, 0x58)), (17, 17, (0x35, 0xC7, 0xB0))):
        rr(x * u, y * u, (x + 10) * u, (y + 10) * u, 2.6 * u, c + (255,))
    out = b''
    for y in range(n):
        out += b'\0'
        for x in range(n):
            q = [px[y * s + j][x * s + i] for j in range(s) for i in range(s)]; a = sum(c[3] for c in q)
            out += bytes([sum(c[k] * c[3] for c in q) // a if a else 0 for k in range(3)] + [a // 16])
    ch = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    return b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', n, n, 8, 6, 0, 0, 0)) + ch(b'IDAT', zlib.compress(out, 9)) + ch(b'IEND', b'')
sizes = [16, 20, 24, 32, 48, 64, 256]; imgs = [png(n) for n in sizes]; at = 6 + 16 * len(sizes)
o = struct.pack('<HHH', 0, 1, len(sizes))
for n, d in zip(sizes, imgs): o += struct.pack('<BBBBHHII', n % 256, n % 256, 0, 0, 1, 32, len(d), at); at += len(d)
open(sys.argv[1], 'wb').write(o + b''.join(imgs))
