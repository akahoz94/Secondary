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

Rect App::widgetRect(int idx, float& outScale) {
    auto& w = st.home.widgets[idx];
    float scale = (float)std::clamp(w.scale, 0.3, 3.0);
    float ws = w.hasW ? (float)std::clamp(w.wscale, 0.3, 3.0) : scale;
    float hs = w.hasH ? (float)std::clamp(w.hscale, 0.3, 3.0) : scale;
    float W0 = std::clamp(320.f * ws + 24.f, 120.f, canvas.w);
    float H0 = std::clamp(300.f * hs + 24.f, 96.f, canvas.h);
    float x = canvas.x + (canvas.w - W0) * (float)std::clamp(w.x, 0.0, 1.0);
    float y = canvas.y + (canvas.h - H0) * (float)std::clamp(w.y, 0.0, 1.0);
    outScale = scale; return { x, y, W0, H0 };
}

void App::addWidgetByKind(const std::wstring& kind) {
    if (st.home.widgets.size() >= 12) { toast(L"最多添加 12 个组件"); return; }
    Widget w; w.id = newId(); w.kind = kind; w.x = 0.5; w.y = 0.5; w.scale = 1;
    if (kind == L"Pomodoro") { w.minutes = 25; w.breakMinutes = 5; }
    if (kind == L"Countdown") w.minutes = 5;
    // pick the first non-overlapping slot on a coarse grid
    std::vector<Rect> occ;
    for (int i = 0; i < (int)st.home.widgets.size(); ++i) { float s; occ.push_back(widgetRect(i, s)); }
    float W0 = 344, H0 = 324; bool placed = false;
    for (int i = 0; i < 24 && !placed; ++i) {
        float cx = canvas.x + (canvas.w > W0 ? (canvas.w - W0) * ((i % 4) / 3.0f) : 0), cy = canvas.y + (canvas.h > H0 ? (canvas.h - H0) * ((i / 4) / 5.0f) : 0);
        Rect cand{ cx, cy, W0, H0 }; bool clash = false;
        for (auto& o : occ) if (cand.x < o.x + o.w - 4 && cand.x + cand.w > o.x + 4 && cand.y < o.y + o.h - 4 && cand.y + cand.h > o.y + 4) { clash = true; break; }
        if (!clash) {
            w.x = canvas.w > W0 ? (cx - canvas.x) / (canvas.w - W0) : 0; w.y = canvas.h > H0 ? (cy - canvas.y) / (canvas.h - H0) : 0; placed = true;
        }
    }
    st.home.widgets.push_back(w); saveSettingsNow(); selectedWidget = (int)st.home.widgets.size() - 1;
    invalidate();
    if (kind == L"Weather") openDialog(DLG_CITY, selectedWidget);
}
void App::removeWidget(int idx) {
    if (idx < 0 || idx >= (int)st.home.widgets.size()) return;
    st.home.widgets.erase(st.home.widgets.begin() + idx); selectedWidget = -1; saveSettingsNow(); toast(L"已移除组件"); invalidate();
}

void App::paintHome(P& p, Rect area) {
    canvas = { area.x + 16, area.y + 36, area.w - 32, area.h - 36 - 64 };
    if (canvas.h < 180) canvas.h = 180;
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
            // resize handle
            if (sel || hov) {
                Rect rh{ f.x + f.w - 20, f.y + f.h - 20, 20, 20 };
                p.round(rh.x + 6, rh.y + 6, 12, 12, 3, th.accent);
                hot(rh, L"wresize:" + std::to_wstring(i));
            }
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
        p.line(cx, cy, cx + sinf(ha) * r * 0.5f, cy - cosf(ha) * r * 0.5f, th.text, 3);
        p.line(cx, cy, cx + sinf(ma) * r * 0.72f, cy - cosf(ma) * r * 0.72f, th.text, 2);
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
        p.text(hm.substr(0, 2), sx, sy, cw, ch, fs * 0.82f, th.text, 1, true);
        p.text(hm.substr(3, 2), sx + cw + 12, sy, cw, ch, fs * 0.82f, th.text, 1, true);
        sx += cw * 2 + 26;
    } else {
        if (!suffix.empty()) { p.text(suffix, sx, sy + 14 * sz, 60, 24 * sz, 15 * sz, th.muted, 0); sx += 52 * sz; }
        p.text(hm, sx, sy, tw + 8, fs + 12, fs, th.text, 0, true, L"Segoe UI Variable Display");
        sx += tw + 10;
    }
    if (st.home.showSeconds) p.text(sec, sx, sy + fs * 0.48f, 60, fs * 0.5f, fs * 0.42f, th.accent, 0, false, L"Segoe UI Variable Display");
    if (st.home.showDate) p.text(fmt(L"%d年%d月%d日  %s", t.wYear, t.wMonth, t.wDay, WD[t.wDayOfWeek]), x + 4, y + fs + 10, 360, 26, 15 * sz, th.muted, 0);
}
