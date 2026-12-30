// Performance page: CPU / GPU / memory / temperatures / disk with live readings and 60s curves.
#include "app.h"
#include <algorithm>
#include <cmath>

static void lineChart(P& p, const Theme& th, Rect r, const std::wstring& title, const std::vector<float>& data,
                      const std::wstring& cur, float maxV, Gdiplus::ARGB color) {
    p.card(r.x, r.y, r.w, r.h, 14, th);
    p.text(title, r.x + 16, r.y + 8, 200, 22, 12, th.muted, 0, true);
    p.text(cur, r.x + r.w - 140, r.y + 6, 124, 26, 18, th.text, 2, true, L"Segoe UI Variable Display");
    Rect g{ r.x + 16, r.y + 38, r.w - 32, r.h - 52 };
    if (g.h < 10) return;
    for (int i = 0; i <= 3; ++i) {
        float gy = g.y + g.h * i / 3;
        p.line(g.x, gy, g.x + g.w, gy, th.dark ? 0x18FFFFFF : 0x30A09070, 1);
    }
    if (data.size() < 2) { p.text(L"采样中…", g.x, g.y, g.w, g.h, 12, th.muted, 1); return; }
    int n = (int)(std::min)(data.size(), (size_t)64);
    Gdiplus::PointF pts[64];
    for (int i = 0; i < n; ++i) {
        float px = g.x + g.w * (float)i / 59.f;
        float pv = std::clamp(data[data.size() - n + i] / (maxV > 0 ? maxV : 100.f), 0.f, 1.f);
        pts[i] = Gdiplus::PointF(px, g.y + g.h - g.h * pv);
    }
    // Catmull-Rom -> cubic Bezier for a smooth, cheap curve
    auto buildCurve = [&](Gdiplus::GraphicsPath& path) {
        path.StartFigure();
        for (int i = 0; i < n - 1; ++i) {
            Gdiplus::PointF a = pts[(std::max)(0, i - 1)], b = pts[i], c = pts[i + 1], d = pts[(std::min)(n - 1, i + 2)];
            Gdiplus::PointF c1(b.X + (c.X - a.X) / 6.f, b.Y + (c.Y - a.Y) / 6.f);
            Gdiplus::PointF c2(c.X - (d.X - b.X) / 6.f, c.Y - (d.Y - b.Y) / 6.f);
            path.AddBezier(b, c1, c2, c);
        }
    };
    // Translucent gradient area fill under the curve
    Gdiplus::GraphicsPath area;
    buildCurve(area);
    area.AddLine(pts[n - 1].X, pts[n - 1].Y, pts[n - 1].X, g.y + g.h);
    area.AddLine(pts[n - 1].X, g.y + g.h, pts[0].X, g.y + g.h);
    area.CloseFigure();
    {
        Gdiplus::Color hi((color & 0x00FFFFFF) | 0x45000000), lo((color & 0x00FFFFFF) | 0x00000000);
        Gdiplus::LinearGradientBrush gb(Gdiplus::RectF(g.x, g.y, g.w, g.h), hi, lo, Gdiplus::LinearGradientModeVertical);
        p.g->FillPath(&gb, &area);
    }
    Gdiplus::GraphicsPath curve; buildCurve(curve);
    { Gdiplus::Pen pen(Gdiplus::Color(color), 1.9f); pen.SetLineJoin(Gdiplus::LineJoinRound); p.g->DrawPath(&pen, &curve); }
    // Highlight the latest sample
    const Gdiplus::PointF& last = pts[n - 1];
    { Gdiplus::SolidBrush halo{ Gdiplus::Color((color & 0x00FFFFFF) | 0x38000000) }; p.g->FillEllipse(&halo, last.X - 6.5f, last.Y - 6.5f, 13.f, 13.f); }
    { Gdiplus::SolidBrush dot{ Gdiplus::Color(color) }; p.g->FillEllipse(&dot, last.X - 3.f, last.Y - 3.f, 6.f, 6.f); }
}

void App::paintGame(P& p, Rect area) {
    p.text(L"S E C O N D A R Y   /   S Y S T E M", area.x, area.y, 400, 18, 10, th.gameAccent, 0, true);
    p.text(L"性能监测", area.x, area.y + 16, 400, 42, 30, th.text, 0, true);
    bool live = metrics.hasCpu;
    float pillW = live ? 72.f : 92.f;
    float px = area.x + area.w - pillW;
    p.round(px, area.y + 12, pillW, 24, 12, th.dark ? 0x222F40 : 0xFFEDE3CE, live ? (th.dark ? 0x446E75 : 0x99A88C70) : th.line);
    p.ellipse(px + 13, area.y + 24, 3.f, 3.f, live ? (th.dark ? 0xFF65DCEC : th.gameAccent) : th.muted);
    p.text(live ? L"LIVE" : L"STANDBY", px + 21, area.y + 12, pillW - 26, 24, 10.5f, live ? th.gameAccent : th.muted, 0, true, L"Consolas");

    float top = area.y + 72;
    float cw = (area.w - 24) / 3, ch = 92;
    auto deg = [](double v, bool ok) -> std::wstring { return ok ? fmt(L"%.0f°C", v) : L"—"; };
    double dr = metrics.diskRead / 1048576.0, dw = metrics.diskWrite / 1048576.0, dt = dr + dw;
    std::wstring diskVal = !metrics.hasDisk ? L"—" : dt >= 100 ? fmt(L"%.0f MB/s", dt) : fmt(L"%.1f MB/s", dt);
    std::wstring diskSub = metrics.hasDisk ? fmt(L"读 %.1f · 写 %.1f MB/s", dr, dw) : L"";
    Gdiplus::ARGB cpuCol = th.gameAccent, gpuCol = 0xFFF2B36B, memCol = 0xFF9AD0A0, tempCol = 0xFFE58A7A, diskCol = 0xFF8CC9E8;
    Gdiplus::ARGB trackCol = th.dark ? 0x1AFFFFFF : 0x33B8A88C;
    struct Cell { const wchar_t* label; std::wstring value; std::wstring sub; float ratio; Gdiplus::ARGB col; bool hasRatio; };
    Cell cells[6] = {
        { L"CPU 使用率", metrics.hasCpu ? fmt(L"%.0f%%", metrics.cpu) : L"—", L"", (float)metrics.cpu / 100.f, cpuCol, metrics.hasCpu },
        { L"GPU 使用率", metrics.hasGpu ? fmt(L"%.0f%%", metrics.gpu) : L"—", L"", (float)std::max(0.0, metrics.gpu) / 100.f, gpuCol, metrics.hasGpu },
        { L"内存", cw < 250 ? fmt(L"%.0f%%", metrics.memPct) : fmt(L"%.0f%% · %.1f/%.0f GB", metrics.memPct, metrics.memUsedGB, metrics.memTotalGB), L"", (float)metrics.memPct / 100.f, memCol, true },
        { L"CPU 温度", deg(metrics.cpuTemp, metrics.hasCpuTemp), L"", (float)std::max(0.0, metrics.cpuTemp) / 100.f, tempCol, metrics.hasCpuTemp },
        { L"GPU 温度", deg(metrics.gpuTemp, metrics.hasGpuTemp), L"", (float)std::max(0.0, metrics.gpuTemp) / 100.f, tempCol, metrics.hasGpuTemp },
        { L"硬盘", diskVal, diskSub, (float)std::min(100.0, dt) / 100.f, diskCol, metrics.hasDisk }
    };
    for (int i = 0; i < 6; ++i) {
        float x = area.x + (i % 3) * (cw + 12), y = top + (i / 3) * (ch + 12);
        p.card(x, y, cw, ch, 14, th);
        bool showRing = cw >= 220;
        float textW = showRing ? cw - 74 : cw - 32;
        p.text(cells[i].label, x + 16, y + 9, textW, 18, 11, cells[i].col, 0, true);
        float vsz = cells[i].value.size() > 8 ? 22.f : (showRing ? 28.f : 24.f);
        p.text(cells[i].value, x + 16, y + 29, textW, 40, vsz, th.text, 0, true, L"Segoe UI Variable Display");
        if (!cells[i].sub.empty()) p.text(cells[i].sub, x + 16, y + 69, textW, 16, 10.5f, th.muted, 0);
        if (showRing && cells[i].hasRatio) p.ring(x + cw - 32, y + ch / 2, 16.f, 3.2f, cells[i].ratio, trackCol, cells[i].col);
    }
    float ny = top + 2 * (ch + 12);
    p.card(area.x, ny, area.w, 44, 12, th);
    auto netBadge = [&](float bx, const wchar_t* glyph, Gdiplus::ARGB col, const std::wstring& val) {
        p.ellipse(bx + 15, ny + 22, 11.f, 11.f, th.dark ? 0x1E3440 : 0xFFEDE3CE);
        p.text(glyph, bx + 4, ny + 11, 22, 22, 13, col, 1, true);
        p.text(val, bx + 32, ny, 130, 44, 14, th.text, 0, true, L"Bahnschrift");
    };
    netBadge(area.x + 6, L"↓", th.gameAccent, metrics.hasNet ? fmt(L"%.2f MB/s", metrics.netDown / 1048576.0) : L"—");
    netBadge(area.x + 172, L"↑", th.muted, metrics.hasNet ? fmt(L"%.2f MB/s", metrics.netUp / 1048576.0) : L"—");
    p.text(L"实时网速", area.x + area.w - 140, ny, 124, 44, 11, th.muted, 2);

    float cy = ny + 56; float avail = area.y + area.h - cy;
    if (avail < 90) return;
    float chartH = (avail - 24) / 3;
    std::wstring gpuCur = metrics.hasGpu ? fmt(L"%.0f%%", metrics.gpu) : L"—";
    lineChart(p, th, { area.x, cy, area.w, chartH }, L"CPU 使用率 · 60 秒", gCpu, metrics.hasCpu ? fmt(L"%.0f%%", metrics.cpu) : L"—", 100, cpuCol);
    lineChart(p, th, { area.x, cy + chartH + 12, area.w, chartH }, L"GPU 使用率 · 60 秒", gGpu, gpuCur, 100, gpuCol);
    if (metrics.hasGpuTemp)
        lineChart(p, th, { area.x, cy + (chartH + 12) * 2, area.w, chartH }, L"GPU 温度 · 60 秒", gGpuTemp, deg(metrics.gpuTemp, true), 100, tempCol);
    else
        lineChart(p, th, { area.x, cy + (chartH + 12) * 2, area.w, chartH }, L"内存使用率 · 60 秒", gMem, fmt(L"%.0f%%", metrics.memPct), 100, memCol);
}
