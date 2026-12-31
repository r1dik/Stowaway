#include "draw.h"
#include <algorithm>
#include <math.h>

Canvas::Canvas(int w_, int h_) : w(std::max(1, w_)), h(std::max(1, h_)) {
    BITMAPINFO i = {}; i.bmiHeader.biSize = sizeof i.bmiHeader; i.bmiHeader.biWidth = w; i.bmiHeader.biHeight = -h; i.bmiHeader.biPlanes = 1; i.bmiHeader.biBitCount = 32;
    dc = CreateCompatibleDC(nullptr);
    bmp = CreateDIBSection(dc, &i, DIB_RGB_COLORS, (void**)&px, nullptr, 0);
    old = (HBITMAP)SelectObject(dc, bmp);
}
Canvas::~Canvas() { SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); }

static inline uint32_t over(uint32_t d, uint32_t rgb, int a) { // rgb is not multiplied, d is
    if (a <= 0) return d;
    int n = 255 - a;
    uint32_t da = d >> 24, dr = d >> 16 & 255, dg = d >> 8 & 255, db = d & 255;
    return ((a * 255 + da * n + 127) / 255) << 24 | (((rgb >> 16 & 255) * a + dr * n + 127) / 255) << 16 | (((rgb >> 8 & 255) * a + dg * n + 127) / 255) << 8 | ((rgb & 255) * a + db * n + 127) / 255;
}
void Canvas::blend(int x, int y, uint32_t rgb, int a) { if (px && x >= 0 && y >= 0 && x < w && y < h) px[y * w + x] = over(px[y * w + x], rgb, a); }

// How far a point is outside a rounded rectangle (negative inside).
static double outside(double x, double y, const RECT& r, double rad, int corners) {
    double cx = (r.left + r.right) / 2.0, cy = (r.top + r.bottom) / 2.0;
    int c = x < cx ? (y < cy ? 1 : 8) : (y < cy ? 2 : 4);
    if (!(corners & c)) rad = 0;
    double qx = fabs(x - cx) - (r.right - r.left) / 2.0 + rad, qy = fabs(y - cy) - (r.bottom - r.top) / 2.0 + rad;
    return std::min(std::max(qx, qy), 0.0) + hypot(std::max(qx, 0.0), std::max(qy, 0.0)) - rad;
}
void Canvas::round(RECT r, double rad, uint32_t rgb, int a, int corners) {
    if (!px) return;
    int k = (int)ceil(rad) + 1;
    for (int y = std::max<int>(0, r.top); y < std::min<int>(h, r.bottom); y++)
        for (int x = std::max<int>(0, r.left); x < std::min<int>(w, r.right); x++) {
            bool corner = (x < r.left + k || x >= r.right - k) && (y < r.top + k || y >= r.bottom - k);
            double c = corner ? .5 - outside(x + .5, y + .5, r, rad, corners) : 1;
            if (c > 0) px[y * w + x] = over(px[y * w + x], rgb, c >= 1 ? a : (int)(a * c + .5));
        }
}
void Canvas::ring(RECT r, double rad, uint32_t rgb, int a, double t) {
    int k = (int)ceil(std::max(rad, t)) + 1;
    for (int y = std::max<int>(0, r.top); y < std::min<int>(h, r.bottom); y++)
        for (int x = std::max<int>(0, r.left); x < std::min<int>(w, r.right); x++) {
            if (x >= r.left + k && x < r.right - k && y >= r.top + k && y < r.bottom - k) { x = r.right - k - 1; continue; }
            double d = outside(x + .5, y + .5, r, rad, 15), c = std::min(1.0, std::max(0.0, .5 - d)) - std::min(1.0, std::max(0.0, .5 - d - t));
            if (c > 0) blend(x, y, rgb, (int)(a * c + .5));
        }
}
void Canvas::image(int x, int y, const uint32_t* src, int sw, int sh, int alpha, bool grey, RECT clip) {
    for (int j = 0; j < sh; j++) for (int i = 0; i < sw; i++) {
        int X = x + i, Y = y + j;
        if (X < clip.left || Y < clip.top || X >= clip.right || Y >= clip.bottom || X < 0 || Y < 0 || X >= w || Y >= h) continue;
        uint32_t s = src[j * sw + i], a = s >> 24, r = s >> 16 & 255, g = s >> 8 & 255, b = s & 255;
        if (!a) continue;
        if (grey) r = g = b = (r * 3 + g * 6 + b) / 10;
        a = a * alpha / 255; r = r * alpha / 255; g = g * alpha / 255; b = b * alpha / 255;
        uint32_t& d = px[Y * w + X]; int n = 255 - a;
        d = (a + ((d >> 24) * n + 127) / 255) << 24 | (r + ((d >> 16 & 255) * n + 127) / 255) << 16 | (g + ((d >> 8 & 255) * n + 127) / 255) << 8 | (b + ((d & 255) * n + 127) / 255);
    }
}
void Canvas::text(const Str& s, RECT r, HFONT f, UINT flags, uint32_t rgb, int a, bool shadow, RECT clip) {
    int tw = r.right - r.left, th = r.bottom - r.top;
    if (tw <= 0 || th <= 0 || s.empty() || !px) return;
    Canvas m(tw, th); if (!m.px) return;
    memset(m.px, 0, tw * th * 4);
    HGDIOBJ o = SelectObject(m.dc, f); SetBkMode(m.dc, TRANSPARENT); SetTextColor(m.dc, 0xFFFFFF);
    RECT q = {0, 0, tw, th}; DrawTextW(m.dc, s.c_str(), (int)s.size(), &q, flags | DT_NOPREFIX); GdiFlush(); SelectObject(m.dc, o);
    auto cover = [&](int x, int y) { return x < 0 || y < 0 || x >= tw || y >= th ? 0 : (int)(m.px[y * tw + x] >> 8 & 255); };
    for (int y = 0; y < th + 1; y++) for (int x = 0; x < tw; x++) {
        int X = r.left + x, Y = r.top + y;
        if (X < clip.left || Y < clip.top || X >= clip.right || Y >= clip.bottom) continue;
        if (shadow) {
            int c = 0; for (int j = -2; j <= 0; j++) for (int i = -1; i <= 1; i++) c += cover(x + i, y + j);
            if (c) blend(X, Y, 0, std::min(200, c / 4) * a / 255);
        }
        if (int c = cover(x, y)) blend(X, Y, rgb, c * a / 255);
    }
}
void Canvas::floor() { for (int i = 0; i < w * h; i++) if (!(px[i] >> 24)) px[i] = 0x01000000; }
void Canvas::show(HWND wnd, POINT at, int alpha) {
    SIZE s = {w, h}; POINT z = {0, 0}; BLENDFUNCTION b = {AC_SRC_OVER, 0, (BYTE)alpha, AC_SRC_ALPHA};
    GdiFlush(); UpdateLayeredWindow(wnd, nullptr, &at, &s, dc, &z, 0, &b, ULW_ALPHA);
}

static struct { int px, weight; HFONT f; } fonts[40]; // three screens with a scale of their own need several each
HFONT fontOf(int px, int weight) {
    for (auto& x : fonts) {
        if (!x.f) { x.px = px; x.weight = weight; x.f = CreateFontW(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"); return x.f; }
        if (x.px == px && x.weight == weight) return x.f;
    }
    dropFonts(); return fontOf(px, weight);
}
void dropFonts() { for (auto& x : fonts) { if (x.f) DeleteObject(x.f); x.f = nullptr; } }
int textHeight(HFONT f) {
    HDC dc = GetDC(nullptr); HGDIOBJ o = SelectObject(dc, f); TEXTMETRICW t; GetTextMetricsW(dc, &t); SelectObject(dc, o); ReleaseDC(nullptr, dc);
    return t.tmHeight;
}
