// Drawing into plain memory: rounded shapes, icons and text with real see-through.
#pragma once
#include "common.h"

struct Canvas {
    int w, h; uint32_t* px = nullptr; HDC dc = nullptr; HBITMAP bmp = nullptr, old = nullptr;
    Canvas(int w, int h);
    ~Canvas();
    void blend(int x, int y, uint32_t rgb, int a); // a 0..255
    void round(RECT r, double rad, uint32_t rgb, int a, int corners = 15); // corners: 1 top left, 2 top right, 4 bottom right, 8 bottom left
    void ring(RECT r, double rad, uint32_t rgb, int a, double thick);
    void image(int x, int y, const uint32_t* src, int sw, int sh, int alpha, bool grey, RECT clip);
    void text(const Str& s, RECT r, HFONT f, UINT flags, uint32_t rgb, int a, bool shadow, RECT clip);
    void floor(); // makes every pixel catch the mouse
    void show(HWND wnd, POINT at, int alpha);
};
HFONT fontOf(int px, int weight); // kept until dropFonts
void dropFonts();
int textHeight(HFONT f);
