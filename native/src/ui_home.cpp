// Home page: clock, widget canvas and frame chrome.
#include "app.h"
#include <algorithm>
#include <cmath>

static const wchar_t* KIND_TITLE_UI(const std::wstring& kind) {
    if (kind == L"Calendar") return L"日历"; if (kind == L"Note") return L"便签"; if (kind == L"Countdown") return L"倒计时";
    if (kind == L"Stopwatch") return L"秒表"; if (kind == L"Todo") return L"待办清单"; if (kind == L"Counter") return L"计数器";
    if (kind == L"TimeProgress") return L"时间进度"; if (kind == L"Media") return L"媒体"; if (kind == L"Weather") return L"天气";
    if (kind == L"EventCountdown") return L"倒数日"; if (kind == L"AiUsage") return L"AI 用量"; if (kind == L"Shortcuts") return L"快捷方式";
    if (kind == L"Pomodoro") return L"番茄钟"; if (kind == L"BluetoothBattery") return L"蓝牙电量"; if (kind == L"Network") return L"网络";
    if (kind == L"VolumeMixer") return L"音量合成器"; if (kind == L"Brightness") return L"屏幕亮度"; return L"组件";
}

Rect App::homeCanvasRect(Rect area) const {
    // Reserve a clear band for the clock when it is anchored near the top.
    float clockH = st.home.y < .34f ? 112.f * (float)std::clamp(st.home.size, .6, 2.0) : 0.f;
    float h = area.h - 36 - 64 - clockH;
    if (h < 180) h = 180;
    return { area.x + 16, area.y + 36 + clockH, area.w - 32, h };
}

Rect App::widgetRect(int idx, float& outScale) {
    auto& w = st.home.widgets[idx];
    float scale = (float)std::clamp(w.scale, 0.3, 3.0);
    float availW = (std::max)(0.f, canvas.w - WPAD), availH = (std::max)(0.f, canvas.h - WPAD);
    scale = (std::min)(scale, (std::min)(availW / WNAT_W, availH / WNAT_H));
    float ws = w.hasW ? (float)std::clamp(w.wscale, 0.3, 3.0) : scale;
    float hs = w.hasH ? (float)std::clamp(w.hscale, 0.3, 3.0) : scale;
    float W0 = (std::min)(canvas.w, (std::max)(WMIN_W, WNAT_W * ws + WPAD));
    float H0 = (std::min)(canvas.h, (std::max)(WMIN_H, WNAT_H * hs + WPAD));
    float x = canvas.x + (canvas.w - W0) * (float)std::clamp(w.x, 0.0, 1.0);
    float y = canvas.y + (canvas.h - H0) * (float)std::clamp(w.y, 0.0, 1.0);
    outScale = scale; return { x, y, W0, H0 };
}

// Placement search mirrors the original WidgetLayout.FindNewPlacement.
static void findWidgetPlacement(Widget& w, const std::vector<Rect>& occ, int ordinal, const Rect& canvas) {
    bool placed = false;
    const float scales[3] = { 1.f, .85f, .72f };
    for (float sc : scales) {
        float W0 = (std::min)(canvas.w, (std::max)(240.f, 320.f * sc + 24.f));
        float H0 = (std::min)(canvas.h, (std::max)(230.f, 300.f * sc + 24.f));
        float limX = (std::max)(0.f, canvas.w - W0), limY = (std::max)(0.f, canvas.h - H0);
        std::vector<float> xs, ys;
        auto axes = [](std::vector<float>& out, const std::vector<Rect>& rs, bool horizontal, float extent, float length) {
            float lim = (std::max)(0.f, extent - length);
            for (auto& r : rs) { float a = horizontal ? r.x : r.y, b = a + (horizontal ? r.w : r.h); out.push_back(b + 12); out.push_back(a - length - 12); }
            out.push_back((std::min)(8.f, lim)); out.push_back(lim);
            std::sort(out.begin(), out.end()); out.erase(std::unique(out.begin(), out.end()), out.end());
        };
        axes(xs, occ, true, canvas.w, W0); axes(ys, occ, false, canvas.h, H0);
        for (float cy : ys) for (float cx : xs) {
            if (cx < 0 || cx > limX || cy < 0 || cy > limY) continue;
            Rect sep{ cx - 6, cy - 6, W0 + 12, H0 + 12 }; bool clash = false;
            for (auto& o : occ) if (o.w > 0 && o.h > 0 && sep.x < o.x + o.w && sep.x + sep.w > o.x && sep.y < o.y + o.h && sep.y + sep.h > o.y) { clash = true; break; }
            if (clash) continue;
            w.x = limX > 1 ? cx / limX : 0; w.y = limY > 1 ? cy / limY : 0;
            w.scale = sc; w.hasW = false; w.hasH = false; placed = true; break;
        }
        if (placed) break;
    }
    if (!placed) {
        float fw = (std::min)(canvas.w, 344.f), fh = (std::min)(canvas.h, 324.f);
        float tx = (std::max)(0.f, canvas.w - fw), ty = (std::max)(0.f, canvas.h - fh);
        w.x = tx * ((ordinal + 1) * 0.61803398875 - std::floor((ordinal + 1) * 0.61803398875));
        w.y = ty * ((ordinal + 1) * 0.38196601125 - std::floor((ordinal + 1) * 0.38196601125));
        w.scale = 1; w.hasW = false; w.hasH = false;
    }
}

void App::normalizeWidgetLayout() {
    auto& ws = st.home.widgets;
    if (ws.size() < 2) return;
    int navH = st.navSize == L"Small" ? 56 : 68;
    int top = 52, bottom = 100, left = 24, right = 24;
    if (st.navPos == L"Top") top += navH + 8; else if (st.navPos == L"Left") left = navH + 24; else if (st.navPos == L"Right") right = navH + 24;
    Rect area{ (float)left, (float)top, (float)(W - left - right), (float)(H - top - bottom) };
    canvas = homeCanvasRect(area);
    // Legacy placements from the pre-WPF-geometry builds stored absolute offsets instead of
    // travel ratios, so every widget collapsed to x/y = 0 or 1. Detect heavy overlap and reflow.
    std::vector<Rect> rs;
    for (int i = 0; i < (int)ws.size(); ++i) { float s; rs.push_back(widgetRect(i, s)); }
    int heavy = 0;
    for (int i = 0; i < (int)ws.size(); ++i)
        for (int j = i + 1; j < (int)ws.size(); ++j) {
            float ix = (std::max)(0.f, (std::min)(rs[i].x + rs[i].w, rs[j].x + rs[j].w) - (std::max)(rs[i].x, rs[j].x));
            float iy = (std::max)(0.f, (std::min)(rs[i].y + rs[i].h, rs[j].y + rs[j].h) - (std::max)(rs[i].y, rs[j].y));
            float minArea = (std::min)(rs[i].w * rs[i].h, rs[j].w * rs[j].h);
            if (minArea > 0 && ix * iy / minArea > 0.15f) ++heavy;
        }
    if (heavy < 2) return;
    int n = (int)ws.size();
    int maxCols = (std::max)(1, (int)std::floor((canvas.w + 12.f) / (WMIN_W + 12.f)));
    int bestCols = 0, bestRows = 0;
    float bestW = 0, bestH = 0, bestScore = 1e9f;
    for (int cols = 1; cols <= maxCols; ++cols) {
        int rows = (n + cols - 1) / cols;
        float cw = (canvas.w - (cols - 1) * 12.f) / cols;
        float ch = (canvas.h - (rows - 1) * 12.f) / rows;
        if (cw < WMIN_W || ch < WMIN_H) continue;
        float ratio = cw / ch;
        float score = std::fabs(std::log(ratio)); // prefer square-ish cards
        if (bestCols == 0 || score < bestScore) { bestScore = score; bestCols = cols; bestRows = rows; bestW = cw; bestH = ch; }
    }
    if (bestCols > 0) {
        for (int i = 0; i < n; ++i) {
            int c = i % bestCols, r = i / bestCols;
            float x = c * (bestW + 12.f), y = r * (bestH + 12.f);
            float travelX = canvas.w - bestW, travelY = canvas.h - bestH;
            Widget& w = ws[i];
            w.x = travelX > 1 ? x / travelX : 0; w.y = travelY > 1 ? y / travelY : 0;
            w.hasW = true; w.wscale = std::clamp((bestW - WPAD) / WNAT_W, 0.3f, 3.0f);
            w.hasH = true; w.hscale = std::clamp((bestH - WPAD) / WNAT_H, 0.3f, 3.0f);
            w.scale = 1;
        }
    } else {
        // Too crowded even at minimum size: cascade with 36px steps so every title stays visible.
        float cw = (std::min)(canvas.w, 344.f), ch = (std::min)(canvas.h, 324.f);
        float travelX = (std::max)(0.f, canvas.w - cw), travelY = (std::max)(0.f, canvas.h - ch);
        for (int i = 0; i < n; ++i) {
            Widget& w = ws[i];
            w.x = travelX > 1 ? (double)std::clamp(i * 24.f / travelX, 0.f, 1.f) : 0;
            w.y = travelY > 1 ? (double)std::clamp(i * 36.f / travelY, 0.f, 1.f) : 0;
            w.scale = .72; w.hasW = false; w.hasH = false;
        }
    }
    saveSettingsNow();
    logLine(L"migrated legacy widget layout: " + std::to_wstring(n) + L" widgets");
}

void App::addWidgetByKind(const std::wstring& kind) {
    if (st.home.widgets.size() >= 12) { toast(L"最多添加 12 个组件"); return; }
    Widget w; w.id = newId(); w.kind = kind; w.x = 0.5; w.y = 0.5; w.scale = 1;
    if (kind == L"Pomodoro") { w.minutes = 25; w.breakMinutes = 5; }
    if (kind == L"Countdown") w.minutes = 5;
    std::vector<Rect> occ;
    for (int i = 0; i < (int)st.home.widgets.size(); ++i) { float s; auto r = widgetRect(i, s); occ.push_back({ r.x - canvas.x, r.y - canvas.y, r.w, r.h }); }
    findWidgetPlacement(w, occ, (int)st.home.widgets.size(), canvas);
    st.home.widgets.push_back(w); saveSettingsNow(); selectedWidget = (int)st.home.widgets.size() - 1;
    invalidate();
    if (kind == L"Weather") openDialog(DLG_CITY, selectedWidget);
}
void App::removeWidget(int idx) {
    if (idx < 0 || idx >= (int)st.home.widgets.size()) return;
    st.home.widgets.erase(st.home.widgets.begin() + idx); selectedWidget = -1; saveSettingsNow(); toast(L"已移除组件"); invalidate();
}

void App::paintHome(P& p, Rect area) {
    canvas = homeCanvasRect(area);
    normalizeWidgetLayout();   // uses the exact same canvas as rendering
    paintClock(p, area);
    // widgets (selected last so it draws on top)
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < (int)st.home.widgets.size(); ++i) {
            if ((pass == 1) != (i == selectedWidget)) continue;
            float s = 1; Rect f = widgetRect(i, s);
            bool hov = hovered(L"wframe:" + std::to_wstring(i)) || (mouseDown && activeCmd.rfind(L"wdrag:" + std::to_wstring(i), 0) == 0);
            bool sel = i == selectedWidget;
            p.card(f.x, f.y, f.w, f.h, th.panelR, th, sel || hov);
            if (sel) p.round(f.x + 1, f.y + 1, f.w - 2, f.h - 2, th.panelR - 1, 0, th.accent, 1.6f);
            hot(f, L"wframe:" + std::to_wstring(i));
            // header
            p.text(KIND_TITLE_UI(st.home.widgets[i].kind), f.x + 16, f.y + 8, f.w - 60, 22, 12, th.muted, 0, true);
            p.text(L"\uE712", f.x + f.w - 34, f.y + 6, 22, 22, 11, th.muted, 1, false, L"Segoe Fluent Icons");
            Rect content{ f.x + 14, f.y + 34, f.w - 28, f.h - 48 };
            if (content.w > 10 && content.h > 10) paintWidget(p, i, f, content);
            hot(Rect{ f.x, f.y, f.w - 36, 32 }, L"wdrag:" + std::to_wstring(i));
            // 8 resize handles (4 corners + 4 edges), same as the original WPF HomeWidget.
            if (sel || hov) {
                auto handle = [&](int edges, Rect hr, bool corner, bool horizontal) {
                    std::wstring cmd = L"w:" + std::to_wstring(i) + L":resize:" + std::to_wstring(edges);
                    Gdiplus::ARGB col = (hovered(cmd) || pressed(cmd)) ? th.text : th.accent;
                    if (corner) p.round(hr.x + (hr.w - 7) / 2, hr.y + (hr.h - 7) / 2, 7, 7, 2, col);
                    else if (horizontal) p.round(hr.x + (hr.w - 18) / 2, hr.y + (hr.h - 3) / 2, 18, 3, 1.5f, col);
                    else p.round(hr.x + (hr.w - 3) / 2, hr.y + (hr.h - 18) / 2, 3, 18, 1.5f, col);
                    hot(hr, cmd);
                };
                float mx = f.x + f.w / 2, my = f.y + f.h / 2;
                handle(3, { f.x, f.y, 22, 22 }, true, false);
                handle(6, { f.x + f.w - 22, f.y, 22, 22 }, true, false);
                handle(9, { f.x, f.y + f.h - 22, 22, 22 }, true, false);
                handle(12, { f.x + f.w - 22, f.y + f.h - 22, 22, 22 }, true, false);
                float ew = (std::max)(10.f, f.w - 44), eh = (std::max)(10.f, f.h - 44);
                handle(2, { mx - ew / 2, f.y, ew, 10 }, false, true);
                handle(8, { mx - ew / 2, f.y + f.h - 10, ew, 10 }, false, true);
                handle(1, { f.x, my - eh / 2, 10, eh }, false, false);
                handle(4, { f.x + f.w - 10, my - eh / 2, 10, eh }, false, false);
            }
        }
    // snap guides (dashed accent lines across the canvas)
    if (guideX >= 0 || guideY >= 0) {
        Gdiplus::Pen gp(Gdiplus::Color(th.accent), 1.f);
        gp.SetDashStyle(Gdiplus::DashStyleDash);
        if (guideX >= 0) p.g->DrawLine(&gp, canvas.x + guideX, canvas.y, canvas.x + guideX, canvas.y + canvas.h);
        if (guideY >= 0) p.g->DrawLine(&gp, canvas.x, canvas.y + guideY, canvas.x + canvas.w, canvas.y + guideY);
    }
    // bottom bar
    float by = canvas.y + canvas.h + 12;
    button(p, Rect{ canvas.x + canvas.w - 250, by, 112, 40 }, L"＋ 组件", L"home:add", 0, 13.5f);
    button(p, Rect{ canvas.x + canvas.w - 128, by, 128, 40 }, L"自定义首页", L"home:custom", 0, 13.5f);
}

void App::paintClock(P& p, Rect area) {
    SYSTEMTIME t; GetLocalTime(&t);
    static const wchar_t* WD[] = { L"星期日", L"星期一", L"星期二", L"星期三", L"星期四", L"星期五", L"星期六" };
    float sz = (float)std::clamp(st.home.size, 0.6, 2.0);
    Gdiplus::ARGB clockCol = th.text;
    if (st.clockColor.size() == 7 && st.clockColor[0] == L'#') {
        unsigned r = 0, g = 0, b = 0;
        if (swscanf_s(st.clockColor.c_str() + 1, L"%02x%02x%02x", &r, &g, &b) == 3)
            clockCol = 0xFF000000 | (r << 16) | (g << 8) | b;
    }
    float bw = 420 * sz, bh = 150 * sz;
    float x = area.x + 8 + (float)st.home.x * (std::max)(0.f, area.w - bw);
    float y = area.y + (float)st.home.y * (std::max)(0.f, area.h - 120);
    if (y < area.y) y = area.y;
    if (st.home.clockStyle == L"Analog") {
        float r = 56 * sz, cx = x + r + 6, cy = y + r + 4;
        p.ellipse(cx, cy, r, r, 0x00000000, th.accent, 2);
        for (int i = 0; i < 12; ++i) {
            float a = i * 3.14159265f / 6; float r1 = r - 8, r2 = r - (i % 3 == 0 ? 16 : 12);
            p.line(cx + sinf(a) * r1, cy - cosf(a) * r1, cx + sinf(a) * r2, cy - cosf(a) * r2, th.muted, i % 3 == 0 ? 2.f : 1.f);
        }
        float ha = (t.wHour % 12 + t.wMinute / 60.f) * 3.14159265f / 6, ma = (t.wMinute + t.wSecond / 60.f) * 3.14159265f / 30, sa = t.wSecond * 3.14159265f / 30;
        p.line(cx, cy, cx + sinf(ha) * r * 0.5f, cy - cosf(ha) * r * 0.5f, clockCol, 3);
        p.line(cx, cy, cx + sinf(ma) * r * 0.72f, cy - cosf(ma) * r * 0.72f, clockCol, 2);
        p.line(cx, cy, cx + sinf(sa) * r * 0.82f, cy - cosf(sa) * r * 0.82f, th.accent, 1.4f);
        p.ellipse(cx, cy, 3.5f, 3.5f, th.accent);
        float tx = cx + r + 18;
        if (st.home.showDate) p.text(fmt(L"%d年%d月%d日  %s", t.wYear, t.wMonth, t.wDay, WD[t.wDayOfWeek]), tx, y + r - 22, 300, 24, 15 * sz, th.text, 0, true);
        p.text(fmt(L"%02d:%02d", t.wHour, t.wMinute), tx, y + r + 2, 220, 30, 20 * sz, th.muted, 0);
        return;
    }
    int hour = t.wHour; std::wstring suffix;
    if (!st.home.use24) { suffix = hour < 12 ? L"上午" : L"下午"; hour = hour % 12; if (hour == 0) hour = 12; }
    std::wstring hm = fmt(L"%02d:%02d", hour, t.wMinute), sec = fmt(L"%02d", t.wSecond);
    float fs = 66 * sz;
    float tw = p.tw(hm, fs, true, L"Segoe UI Variable Display"); if (tw < 1) tw = p.tw(hm, fs, true);
    float sx = x, sy = y;
    if (st.home.clockStyle == L"Flip") {
        float cw = p.tw(L"00", fs, true) + 18, ch = fs + 26;
        p.card(sx, sy, cw, ch, 14, th);
        p.card(sx + cw + 12, sy, cw, ch, 14, th);
        p.text(hm.substr(0, 2), sx, sy, cw, ch, fs * 0.82f, clockCol, 1, true);
        p.text(hm.substr(3, 2), sx + cw + 12, sy, cw, ch, fs * 0.82f, clockCol, 1, true);
        sx += cw * 2 + 26;
    } else {
        if (!suffix.empty()) { p.text(suffix, sx, sy + 14 * sz, 60, 24 * sz, 15 * sz, th.muted, 0); sx += 52 * sz; }
        p.text(hm, sx, sy, tw + 8, fs + 12, fs, clockCol, 0, true, L"Segoe UI Variable Display");
        sx += tw + 10;
    }
    if (st.home.showSeconds) p.text(sec, sx, sy + fs * 0.48f, 60, fs * 0.5f, fs * 0.42f, th.accent, 0, false, L"Segoe UI Variable Display");
    if (st.home.showDate) p.text(fmt(L"%d年%d月%d日  %s", t.wYear, t.wMonth, t.wDay, WD[t.wDayOfWeek]), x + 4, y + fs + 10, 360, 26, 15 * sz, th.muted, 0);
}
