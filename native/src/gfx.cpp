#include "gfx.h"
#include <algorithm>
#include <map>
#include <cmath>

using namespace Gdiplus;
static inline Color C(ARGB v) { return Color(v); }

bool systemDark() {
    HKEY k; bool dark = true;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_READ, &k) == ERROR_SUCCESS) {
        DWORD v = 0, sz = 4, ty = 0; if (RegQueryValueExW(k, L"AppsUseLightTheme", nullptr, &ty, (BYTE*)&v, &sz) == ERROR_SUCCESS) dark = v == 0; RegCloseKey(k);
    }
    return dark;
}
Theme makeTheme(bool dark) {
    Theme t; t.dark = dark;
    if (dark) {
        t.canvas = 0xFF111B29; t.surface = 0xC9223041; t.sheet = 0xFF141E27; t.inset = 0x80202C3C; t.text = 0xFFEFF4F7; t.muted = 0xFFBDCDD6;
        t.line = 0xFF425365; t.hover = 0xFF354455; t.selected = 0xFF304D51; t.accent = 0xFFA8C6E1; t.accentSoft = 0xFF293F40; t.decoration = 0xFF3C596B;
        t.gameAccent = 0xFF65DCEC;
    } else {
        // Warm paper palette: ivory / cream with ink-brown text, low glare on secondary screens.
        t.canvas = 0xFFF0E9D8; t.surface = 0xD9FAF4E6; t.sheet = 0xFFF7F0E0; t.inset = 0x99E4D8C0; t.text = 0xFF2E2A22; t.muted = 0xFF6E6656;
        t.line = 0xFFD6C9AE; t.hover = 0xFFE6DBC2; t.selected = 0xFFE2E5D3; t.accent = 0xFF7A6A55; t.accentSoft = 0xFFE9DEC9; t.decoration = 0xFFC9B89B;
        t.gameAccent = 0xFF8C6A4A;
    }
    if (dark) {
        // translucent dock in the canvas hue so it blends into the page
        t.rail = 0xCC1A2636; t.railBorder = 0x26FFFFFF; t.railBtn = 0x16FFFFFF; t.railHover = 0x26FFFFFF; t.railIcon = 0xFFEFF4F7;
        t.railSel = 0xFFA8C6E1; t.railSelIcon = 0xFF111B29; t.railDivider = 0x26FFFFFF;
    } else {
        t.rail = 0xD9F7F0E0; t.railBorder = 0x99D6C9AE; t.railBtn = 0x99E4D8C0; t.railHover = 0xCCE6DBC2; t.railIcon = 0xFF5A5244;
        t.railSel = 0xFF7A6A55; t.railSelIcon = 0xFFFFFAF0; t.railDivider = 0x33C9B89B;
    }
    return t;
}

static void roundedPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    if (r <= 0.01f) { path.AddRectangle(Gdiplus::RectF(x, y, w, h)); return; }
    float d = r * 2;
    path.AddArc(x, y, d, d, 180, 90); path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90); path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
}
void P::round(float x, float y, float w, float h, float r, ARGB fill, ARGB stroke, float sw) {
    if (w <= 0 || h <= 0) return;
    r = (std::min)(r, (std::min)(w, h) / 2.0f);
    Gdiplus::GraphicsPath path;
    roundedPath(path, x, y, w, h, r);
    if (fill != 0) { SolidBrush b(C(fill)); g->FillPath(&b, &path); }
    if (stroke != 0 && sw > 0) { Pen p(C(stroke), sw); g->DrawPath(&p, &path); }
}
// Soft two-tone surface with a hairline top highlight: reads as depth without any runtime cost.
void P::card(float x, float y, float w, float h, float r, const Theme& th, bool hover) {
    if (w <= 0 || h <= 0) return;
    r = (std::min)(r, (std::min)(w, h) / 2.0f);
    Gdiplus::GraphicsPath path;
    roundedPath(path, x, y, w, h, r);
    ARGB top, bot, edge;
    if (th.dark) {
        top = hover ? 0xE036485D : 0xD22C3B4F; bot = hover ? 0xCA263547 : 0xBE1F2C3C;
        edge = hover ? th.accent : th.line;
    } else {
        top = hover ? 0xF2FBF6E4 : 0xEBFAF5E8; bot = hover ? 0xDDEFE2C8 : 0xD9F3EAD6;
        edge = hover ? th.accent : th.line;
    }
    Gdiplus::LinearGradientBrush gb(Gdiplus::RectF(x, y, w, h), C(top), C(bot), Gdiplus::LinearGradientModeVertical);
    g->FillPath(&gb, &path);
    Pen pen(C(edge), hover ? 1.4f : 1.f); g->DrawPath(&pen, &path);
    if (r > 2 && w > r * 2 + 4) {
        Pen hp(C(th.dark ? 0x1CFFFFFF : 0x66C0A882), 1.f);
        g->DrawLine(&hp, x + r, y + 0.5f, x + w - r, y + 0.5f);
    }
}
void P::ring(float cx, float cy, float radius, float thickness, float ratio, ARGB track, ARGB fill) {
    Gdiplus::RectF box(cx - radius, cy - radius, radius * 2, radius * 2);
    Pen tp(C(track), thickness); tp.SetStartCap(Gdiplus::LineCapRound); tp.SetEndCap(Gdiplus::LineCapRound);
    g->DrawArc(&tp, box, -90.f, 360.f);
    if (ratio > 0.001f) {
        Pen fp(C(fill), thickness); fp.SetStartCap(Gdiplus::LineCapRound); fp.SetEndCap(Gdiplus::LineCapRound);
        g->DrawArc(&fp, box, -90.f, 360.f * std::clamp(ratio, 0.f, 1.f));
    }
}
void P::rect(float x, float y, float w, float h, ARGB fill) { if (fill == 0 || w <= 0 || h <= 0) return; SolidBrush b(C(fill)); g->FillRectangle(&b, x, y, w, h); }
void P::line(float x1, float y1, float x2, float y2, ARGB c, float sw) { Pen p(C(c), sw); g->DrawLine(&p, x1, y1, x2, y2); }
void P::ellipse(float cx, float cy, float rx, float ry, ARGB fill, ARGB stroke, float sw) {
    if (fill != 0) { SolidBrush b(C(fill)); g->FillEllipse(&b, cx - rx, cy - ry, rx * 2, ry * 2); }
    if (stroke != 0) { Pen p(C(stroke), sw); g->DrawEllipse(&p, cx - rx, cy - ry, rx * 2, ry * 2); }
}

struct FontKey {
    std::wstring fam; float size; bool bold;
    bool operator<(const FontKey& o) const { if (fam != o.fam) return fam < o.fam; if (size != o.size) return size < o.size; return bold < o.bold; }
};
static std::map<FontKey, Font*> fontCache;
static Font* getFont(const std::wstring& fam, float size, bool bold) {
    FontKey k{fam, size, bold}; auto it = fontCache.find(k);
    if (it != fontCache.end()) return it->second;
    FontFamily ff(fam.c_str());
    Font* f = new Font(&ff, size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    if (f->GetLastStatus() != Ok) { delete f; FontFamily def(L"Microsoft YaHei UI"); f = new Font(&def, size, bold ? FontStyleBold : FontStyleRegular, UnitPixel); }
    if (fontCache.size() > 64) { for (auto& kv : fontCache) delete kv.second; fontCache.clear(); }
    fontCache[k] = f; return f;
}
static float inkCenterY(P& p, Font* f, const std::wstring& fam) {
    // optical centre of typical glyphs (CJK + Latin ascender/descender) relative to draw origin
    static std::map<FontKey, float> cache;
    FontKey k{ fam, f->GetSize(), f->GetStyle() == FontStyleBold };
    auto it = cache.find(k); if (it != cache.end()) return it->second;
    StringFormat sf(StringFormat::GenericTypographic()); sf.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
    const wchar_t* sample = (fam.find(L"Icons") != std::wstring::npos) ? L"\uE80F" : L"国Ag";
    RectF box; p.g->MeasureString(sample, (INT)wcslen(sample), f, PointF(0, 0), &sf, &box);
    float cy = box.Y + box.Height / 2; cache[k] = cy; return cy;
}
float P::tw(const std::wstring& t, float size, bool bold, const wchar_t* fam) {
    if (t.empty()) return 0;
    Font* f = getFont(fam, size, bold);
    StringFormat sf(StringFormat::GenericTypographic()); sf.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
    RectF box; g->MeasureString(t.c_str(), (INT)t.size(), f, PointF(0, 0), &sf, &box);
    return box.Width;
}
void P::text(const std::wstring& t, float x, float y, float w, float h, float size, ARGB c, int align, bool bold, const wchar_t* fam, bool wrap) {
    if (t.empty() || c == 0 || w <= 0) return;
    Font* f = getFont(fam, size, bold);
    SolidBrush b(C(c));
    if (wrap) {
        StringFormat sf; sf.SetAlignment(StringAlignmentNear); sf.SetLineAlignment(StringAlignmentNear);
        sf.SetTrimming(StringTrimmingEllipsisWord); sf.SetFormatFlags(0);
        RectF r(x, y, w, h);
        g->DrawString(t.c_str(), (INT)t.size(), f, r, &sf, &b);
        return;
    }
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
    RectF box; g->MeasureString(t.c_str(), (INT)t.size(), f, PointF(0, 0), &sf, &box);
    const std::wstring* draw = &t; std::wstring clipped;
    if (box.Width > w && t.size() > 1) {
        size_t lo = 0, hi = t.size();
        while (lo < hi) {
            size_t mid = (lo + hi + 1) / 2; std::wstring cand = t.substr(0, mid) + L"…";
            RectF cb; g->MeasureString(cand.c_str(), (INT)cand.size(), f, PointF(0, 0), &sf, &cb);
            if (cb.Width <= w) lo = mid; else hi = mid - 1;
        }
        clipped = lo > 0 ? t.substr(0, lo) + L"…" : L"…";
        draw = &clipped; g->MeasureString(draw->c_str(), (INT)draw->size(), f, PointF(0, 0), &sf, &box);
    }
    float tx = x; if (align == 1) tx = x + (w - box.Width) / 2; else if (align == 2) tx = x + w - box.Width;
    float ty = y + h / 2 - inkCenterY(*this, f, fam);
    g->DrawString(draw->c_str(), (INT)draw->size(), f, PointF(tx, ty), &sf, &b);
}
void P::image(Image* img, float x, float y, float w, float h) {
    if (!img || !g || w <= 0 || h <= 0) return;
    g->SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g->SetPixelOffsetMode(PixelOffsetModeHighQuality);
    g->DrawImage(img, x, y, w, h);
    g->SetPixelOffsetMode(PixelOffsetModeHalf);
}
void P::clip(const ::Rect& r) { g->SetClip(RectF(r.x, r.y, r.w, r.h), CombineModeIntersect); }
void P::unclip() { g->ResetClip(); }
