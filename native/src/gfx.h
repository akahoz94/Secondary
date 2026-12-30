// Theme tokens and GDI+ painter helpers (all coordinates in DIPs).
#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <string>
#include <vector>

struct Rect { float x = 0, y = 0, w = 0, h = 0; bool in(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; } };

struct Theme {
    bool dark = true; float panelR = 18, ctrlR = 10, navR = 16;
    Gdiplus::ARGB canvas, surface, sheet, inset, text, muted, line, hover, selected, accent, accentSoft, decoration;
    Gdiplus::ARGB rail, railBorder, railBtn, railHover, railIcon, railSel, railSelIcon, railDivider;
    Gdiplus::ARGB gameAccent;
};
Theme makeTheme(bool dark);
bool systemDark();

struct P {
    Gdiplus::Graphics* g = nullptr;
    void round(float x, float y, float w, float h, float r, Gdiplus::ARGB fill, Gdiplus::ARGB stroke = 0, float sw = 1);
    void card(float x, float y, float w, float h, float r, const Theme& th, bool hover = false);
    void ring(float cx, float cy, float radius, float thickness, float ratio, Gdiplus::ARGB track, Gdiplus::ARGB fill);
    void rect(float x, float y, float w, float h, Gdiplus::ARGB fill);
    void line(float x1, float y1, float x2, float y2, Gdiplus::ARGB c, float sw = 1);
    void ellipse(float cx, float cy, float rx, float ry, Gdiplus::ARGB fill, Gdiplus::ARGB stroke = 0, float sw = 1);
    float tw(const std::wstring& t, float size, bool bold = false, const wchar_t* fam = L"Microsoft YaHei UI");
    void text(const std::wstring& t, float x, float y, float w, float h, float size, Gdiplus::ARGB c, int align = 0, bool bold = false,
        const wchar_t* fam = L"Microsoft YaHei UI", bool wrap = false);
    void image(Gdiplus::Image* img, float x, float y, float w, float h);
    void clip(const Rect& r);
    void unclip();
};
