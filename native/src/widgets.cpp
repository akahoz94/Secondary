// Widget rendering and interaction for all home widget kinds.
#include "app.h"
#include <algorithm>
#include <cmath>

static std::wstring fmtRate(double bps) {
    if (bps < 1024) return fmt(L"%.0f B/s", bps);
    if (bps < 1024 * 1024) return fmt(L"%.1f KB/s", bps / 1024);
    return fmt(L"%.2f MB/s", bps / 1048576);
}
static bool parseDate(const std::wstring& s, int& y, int& m, int& d) { return swscanf_s(s.c_str(), L"%d-%d-%d", &y, &m, &d) == 3; }
static int daysInMonth(int y, int m) { static const int D[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29; return D[(m - 1) % 12]; }
static int weekdayOfFirst(int y, int m) {
    SYSTEMTIME st{}; st.wYear = (WORD)y; st.wMonth = (WORD)m; st.wDay = 1; FILETIME ft; SYSTEMTIME out{};
    if (!SystemTimeToFileTime(&st, &ft) || !FileTimeToSystemTime(&ft, &out)) return 0; return out.wDayOfWeek; // 0=Sunday
}

static void drawBar(P& p, float x, float y, float w, float h, float t, Gdiplus::ARGB fill, Gdiplus::ARGB track) {
    p.round(x, y, w, h, h / 2, track); if (t > 0) p.round(x, y, (std::max)(h * 0.6f, w * std::clamp(t, 0.f, 1.f)), h, h / 2, fill);
}
static bool drawBtn(P& p, App& a, const Rect& r, const std::wstring& label, const std::wstring& cmd, bool primary = false) {
    return a.button(p, r, label, cmd, primary ? 1 : 0, 12.f);
}

void App::paintWidget(P& p, int idx, Rect frame, Rect c) {
    paintWidgetKind(p, st.home.widgets[idx], c);
}

void App::paintWidgetKind(P& p, Widget& w, Rect c) {
    int idx = -1; for (int i = 0; i < (int)st.home.widgets.size(); ++i) if (&st.home.widgets[i] == &w) idx = i;
    if (idx < 0) return;
    std::wstring P_ = L"w:" + std::to_wstring(idx) + L":";
    const float x = c.x, y = c.y, W0 = c.w, H0 = c.h;
    p.clip(c);

    if (w.kind == L"Calendar") {
        SYSTEMTIME t; GetLocalTime(&t);
        if (w.calY == 0) { w.calY = t.wYear; w.calM = t.wMonth; }
        p.text(fmt(L"%d年%d月", w.calY, w.calM), x + 2, y, W0 - 72, 26, 15, th.text, 0, true);
        Rect b1{ x + W0 - 62, y + 1, 28, 26 }, b2{ x + W0 - 30, y + 1, 28, 26 };
        p.round(b1.x, b1.y, b1.w, b1.h, 6, hovered(P_ + L"cal:-1") ? th.hover : th.inset); p.text(L"‹", b1.x, b1.y - 2, b1.w, b1.h, 20, th.text, 1); hot(b1, P_ + L"cal:-1");
        p.round(b2.x, b2.y, b2.w, b2.h, 6, hovered(P_ + L"cal:1") ? th.hover : th.inset); p.text(L"›", b2.x, b2.y - 2, b2.w, b2.h, 20, th.text, 1); hot(b2, P_ + L"cal:1");
        float gy = y + 30, gh = H0 - 32; if (gh < 60) gh = 60;
        float cw = W0 / 7, rh = gh / 6.4f;
        const wchar_t* wd[7] = { L"一", L"二", L"三", L"四", L"五", L"六", L"日" };
        for (int i = 0; i < 7; ++i) p.text(wd[i], x + i * cw, gy, cw, rh * 0.8f, 11, th.muted, 1);
        int first = (weekdayOfFirst(w.calY, w.calM) + 6) % 7, days = daysInMonth(w.calY, w.calM);
        for (int d = 1; d <= days; ++d) {
            int cell = first + d - 1, col = cell % 7, row = cell / 7; if (row > 5) break;
            float cx = x + col * cw + cw / 2, cy = gy + rh * 0.8f + row * rh + rh / 2;
            bool today = w.calY == t.wYear && w.calM == t.wMonth && d == t.wDay;
            if (today) p.ellipse(cx, cy, (std::min)(cw, rh) * 0.42f, (std::min)(cw, rh) * 0.42f, th.accent);
            p.text(std::to_wstring(d), cx - cw / 2, cy - rh / 2, cw, rh, 12, today ? th.canvas : (col >= 5 ? th.muted : th.text), 1, today);
        }
    } else if (w.kind == L"Note") {
        if (w.text.empty()) p.text(L"双击编辑便签…", x, y, W0, H0, 13, th.muted, 1);
        else p.text(w.text, x + 2, y + 2, W0 - 4, H0 - 4, 13, th.text, 0, false, L"Microsoft YaHei UI", true);
        hot(c, P_ + L"edit");
    } else if (w.kind == L"Media") {
        // Layout mirrors the original WPF widget: heading, 72px artwork tile, meta, progress, controls, state.
        p.text(L"NOW PLAYING  /  SYSTEM AUDIO", x, y, W0, 16, 9.5f, th.muted, 0, true);
        bool has = media.has;
        std::wstring title = !has ? L"尚未播放媒体" : (media.title.empty() ? L"未提供标题" : media.title);
        std::wstring artist = !has ? L"等待 Windows 媒体会话" : (media.artist.empty() ? L"未提供歌手" : media.artist);
        float tile = 72, hy = y + 18;
        if (has && mediaArt) {
            Gdiplus::GraphicsPath path; float d = 24;
            path.AddArc(x, hy, d, d, 180, 90); path.AddArc(x + tile - d, hy, d, d, 270, 90);
            path.AddArc(x + tile - d, hy + tile - d, d, d, 0, 90); path.AddArc(x, hy + tile - d, d, d, 90, 90);
            path.CloseFigure();
            p.g->SetClip(&path, Gdiplus::CombineModeIntersect);
            float bw = (float)mediaArt->GetWidth(), bh = (float)mediaArt->GetHeight();
            if (bw > 0 && bh > 0) {
                float sc = (std::max)(tile / bw, tile / bh), dw = bw * sc, dh = bh * sc;
                p.image(mediaArt.get(), x + (tile - dw) / 2, hy + (tile - dh) / 2, dw, dh);
            }
            p.g->ResetClip(); p.clip(c);
            p.round(x, hy, tile, tile, 12, 0, th.line, 1);
        } else {
            p.round(x, hy, tile, tile, 12, th.inset, th.line);
            p.text(L"\uE8D6", x, hy, tile, tile, 31, th.accent, 1, false, L"Segoe Fluent Icons");
        }
        float mx = x + tile + 12, mw = W0 - tile - 12;
        p.text(title, mx, hy + 8, mw, 28, 18, th.text, 0, true);
        p.text(artist, mx, hy + 38, mw, 20, 12, th.muted, 0);
        // progress + time
        int64_t dur = has && media.durMs > 0 ? media.durMs : 0;
        int64_t pos = has ? media.posMs + (media.playing ? (nowMs() - mediaStamp) : 0) : 0;
        if (dur > 0) { if (pos > dur) pos = dur; if (pos < 0) pos = 0; } else pos = 0;
        float trackY = hy + tile + 14;
        drawBar(p, x, trackY, W0, 5, dur > 0 ? (float)pos / (float)dur : 0.f, th.accent, th.line);
        auto clock = [](int64_t ms) -> std::wstring {
            if (ms <= 0) return L"—:—";
            int64_t s = ms / 1000, h = s / 3600, m = (s / 60) % 60, sec = s % 60;
            if (h > 0) return fmt(L"%lld:%02lld:%02lld", (long long)h, (long long)m, (long long)sec);
            return fmt(L"%lld:%02lld", (long long)m, (long long)sec);
        };
        p.text(dur > 0 ? clock(pos) + L"  /  " + clock(dur) : L"—:—  /  —:—", x, trackY + 8, W0, 18, 10.5f, th.muted, 2);
        // controls: previous 42x38, play/pause 52x44, next 42x38
        float by = trackY + 34, pw = 42, tw2 = 52, ph = 38, gap = 8;
        float bx = x + (W0 - (pw * 2 + tw2 + gap * 2)) / 2;
        auto ctrl = [&](const Rect& r, const wchar_t* glyph, const std::wstring& cmd, bool primary, bool enabled) {
            std::wstring hc = cmd;
            Gdiplus::ARGB bg = primary ? th.selected : th.inset;
            if (enabled && hovered(hc)) bg = primary ? (dark ? 0xFF3C5F64 : 0xFFB4DAD5) : th.hover;
            p.round(r.x, r.y, r.w, r.h, 10, bg, th.line, 1);
            p.text(glyph, r.x, r.y, r.w, r.h, 16, enabled ? th.text : th.muted, 1, false, L"Segoe Fluent Icons");
            if (enabled) hot(r, cmd);
        };
        ctrl(Rect{ bx, by + 3, pw, ph }, L"\uE892", P_ + L"mprev", false, has && media.canPrev);
        ctrl(Rect{ bx + pw + gap, by, tw2, 44 }, media.playing ? L"\uE769" : L"\uE768", P_ + L"mtoggle", true, has && media.canToggle);
        ctrl(Rect{ bx + pw + gap + tw2 + gap, by + 3, pw, ph }, L"\uE893", P_ + L"mnext", false, has && media.canNext);
        std::wstring state = has ? (media.playing ? L"播放中" : L"已暂停") : (media.err ? L"无法读取系统媒体会话" : L"");
        if (!state.empty()) p.text(state, x, by + 48, W0, 16, 11, th.muted, 1);
    } else if (w.kind == L"Todo") {
        int maxRows = (int)((H0 - 40) / 30); if (maxRows < 1) maxRows = 1;
        int shown = (std::min)(maxRows, (int)w.tasks.size());
        for (int j = 0; j < shown; ++j) {
            float ry = y + j * 30; Rect row{ x, ry, W0, 28 }; std::wstring cmd = P_ + L"todo:" + std::to_wstring(j);
            if (hovered(cmd)) p.round(x - 4, ry, W0 + 8, 28, 6, th.inset);
            p.round(x + 2, ry + 6, 16, 16, 4, w.tasks[j].done ? th.accent : 0, w.tasks[j].done ? th.accent : th.muted, 1.2f);
            if (w.tasks[j].done) p.text(L"\uE73E", x + 2, ry + 6, 16, 16, 9, th.canvas, 1, false, L"Segoe Fluent Icons");
            p.text(w.tasks[j].text, x + 26, ry, W0 - 28, 28, 13, w.tasks[j].done ? th.muted : th.text, 0);
            if (w.tasks[j].done) { float tw = (std::min)(p.tw(w.tasks[j].text, 13), W0 - 30); p.line(x + 26, ry + 14, x + 26 + tw, ry + 14, th.muted, 1); }
            hot(row, cmd);
        }
        if (w.tasks.empty()) p.text(L"还没有待办，点击下方添加", x, y, W0, H0 - 34, 12, th.muted, 1);
        Rect add{ x, y + H0 - 30, W0, 28 };
        drawBtn(p, *this, add, L"＋ 添加待办", P_ + L"todoadd");
    } else if (w.kind == L"TimeProgress") {
        // Mirrors the original WPF widget: date heading, three labelled bars, quiet footer.
        SYSTEMTIME t; GetLocalTime(&t);
        static const wchar_t* WD[] = { L"星期日", L"星期一", L"星期二", L"星期三", L"星期四", L"星期五", L"星期六" };
        double dayFrac = (t.wHour * 3600.0 + t.wMinute * 60 + t.wSecond) / 86400.0;
        int wd = (t.wDayOfWeek + 6) % 7;
        double weekFrac = (wd + dayFrac) / 7.0;
        int yday = 0; for (int m = 1; m < t.wMonth; ++m) yday += daysInMonth(t.wYear, m); yday += t.wDay - 1;
        double yearFrac = (yday + dayFrac) / (daysInMonth(t.wYear, 2) == 29 ? 366.0 : 365.0);
        struct Row { const wchar_t* name; double v; };
        Row rows[3] = { { L"今日", dayFrac }, { L"本周", weekFrac }, { L"今年", yearFrac } };
        p.text(fmt(L"%d月%d日 · %s", t.wMonth, t.wDay, WD[t.wDayOfWeek]), x + 2, y, W0 - 4, 26, 16, th.text, 0, true);
        float top = y + 32, rh = (H0 - 54) / 3; if (rh < 30) rh = 30;
        for (int i = 0; i < 3; ++i) {
            float ry = top + i * rh;
            p.text(rows[i].name, x + 2, ry, 80, 20, 12.5f, th.muted, 0);
            p.text(fmt(L"%.0f%%", rows[i].v * 100), x + W0 - 84, ry, 82, 20, 12.5f, th.text, 2, true);
            drawBar(p, x + 2, ry + 23, W0 - 4, 6, (float)rows[i].v, th.accent, th.inset);
        }
        if (H0 > 150) p.text(L"本机时间 · 周一开始 · 每分钟更新", x, y + H0 - 18, W0, 16, 10.5f, th.muted, 1);
    } else if (w.kind == L"Weather") {
        if (!w.hasLoc) {
            p.text(L"尚未设置城市", x, y, W0, H0 - 44, 14, th.muted, 1);
            drawBtn(p, *this, Rect{ x + W0 / 2 - 54, y + H0 - 40, 108, 32 }, L"设置城市", P_ + L"city", true);
        } else if (w.wBusy) {
            p.text(L"正在获取天气…", x, y, W0, H0, 13, th.muted, 1);
        } else if (w.wOk) {
            p.text(w.locName + (w.locRegion.empty() ? L"" : L" · " + w.locRegion), x + 2, y, W0 - 36, 22, 15, th.text, 0, true);
            Rect gear{ x + W0 - 30, y + 1, 28, 24 };
            p.round(gear.x, gear.y, gear.w, gear.h, 6, hovered(P_ + L"city") ? th.hover : th.inset);
            p.text(L"\uE713", gear.x, gear.y, gear.w, gear.h, 12, th.muted, 1, false, L"Segoe Fluent Icons");
            hot(gear, P_ + L"city");
            const wchar_t* icon = L"\u2600";
            if (w.wDesc.find(L"雨") != std::wstring::npos || w.wDesc.find(L"雪") != std::wstring::npos) icon = L"\u2602";
            else if (w.wDesc.find(L"云") != std::wstring::npos || w.wDesc.find(L"阴") != std::wstring::npos || w.wDesc.find(L"雾") != std::wstring::npos) icon = L"\u2601";
            float hy = y + 28;
            p.round(x, hy, 72, 72, 14, th.inset, th.line);
            p.text(icon, x, hy, 72, 72, 36, th.accent, 1, false, L"Segoe UI Symbol");
            p.text(fmt(L"%.0f°", w.wTemp), x + 84, hy - 2, W0 - 88, 72, 48, th.text, 0, true, L"Bahnschrift");
            float dy = hy + 80;
            p.text(w.wDesc, x + 2, dy, W0 - 4, 22, 15, th.accent, 0, true);
            p.text(fmt(L"体感 %.0f° · 湿度 %.0f%% · 风速 %.0f km/h", w.wFeel, w.wHum, w.wWind), x + 2, dy + 24, W0 - 4, 18, 11.5f, th.muted, 0);
            if (H0 > 174) p.text(L"点击天气图标或设置可更换城市", x + 2, y + H0 - 18, W0 - 4, 16, 10.5f, th.muted, 1);
            hot(Rect{ x, hy, 72, 72 }, P_ + L"city");
        } else {
            p.text(w.wErr.empty() ? L"天气获取失败" : w.wErr, x, y, W0, H0 - 44, 12, th.muted, 1);
            drawBtn(p, *this, Rect{ x + W0 / 2 - 44, y + H0 - 40, 88, 30 }, L"重试", P_ + L"retry");
        }
    } else if (w.kind == L"Shortcuts") {
        float gridTop = y, gridH = H0 - 40;
        if (w.shortcutIds.empty()) p.text(L"把常用网址或程序固定到这里", x, y, W0, gridH, 12, th.muted, 1);
        else {
            int cols = W0 >= 300 ? 3 : 2; float gap = 8; float tw = (W0 - gap * (cols - 1)) / cols, thh = (std::min)(64.f, gridH);
            int maxTiles = (int)((gridH + gap) / (thh + gap)) * cols;
            for (int i = 0; i < (int)w.shortcutIds.size() && i < maxTiles; ++i) {
                int si = -1; for (int k = 0; k < (int)shortcuts.size(); ++k) if (shortcuts[k].id == w.shortcutIds[i]) { si = k; break; }
                float tx = x + (i % cols) * (tw + gap), ty = y + (i / cols) * (thh + gap); std::wstring cmd = si >= 0 ? P_ + L"run:" + w.shortcutIds[i] : L"";
                bool hov = !cmd.empty() && hovered(cmd);
                p.round(tx, ty, tw, thh, 10, hov ? th.hover : th.inset, th.line);
                if (si >= 0) {
                    Rect ib{ tx + 6, ty + 5, 22, 22 };
                    if (!drawIcon(p, shortcuts[si].steps.empty() ? L"" : shortcuts[si].steps[0].target, ib, 1))
                        p.text(L"\uE8A7", ib.x, ib.y, ib.w, ib.h, 13, th.accent, 1, false, L"Segoe Fluent Icons");
                    p.text(shortcuts[si].name, tx + 8, ty + 30, tw - 14, thh - 34, 12, th.text, 0);
                    hot(Rect{ tx, ty, tw, thh }, cmd);
                }
            }
        }
        // Mirrors the original WPF widget: add shortcut, add website, manage launchpad.
        float by = y + H0 - 34, bw = (W0 - 12) / 3;
        drawBtn(p, *this, Rect{ x, by, bw, 30 }, L"＋ 添加快捷方式", P_ + L"addscfile");
        drawBtn(p, *this, Rect{ x + bw + 6, by, bw, 30 }, L"＋ 添加网址", P_ + L"addweb");
        drawBtn(p, *this, Rect{ x + (bw + 6) * 2, by, bw, 30 }, L"管理全部", P_ + L"addsc");
    } else if (w.kind == L"Pomodoro") {
        // Mirrors the original WPF widget: phase eyebrow, large centered readout,
        // duration summary, start/skip/reset row and completed count.
        int64_t total = (int64_t)(w.pomoBreak ? w.breakMinutes : w.minutes) * 60;
        int64_t elapsed = w.tAccum + (w.running ? (nowMs() - w.tStart) / 1000 : 0);
        int64_t remain = (std::max)((int64_t)0, total - elapsed);
        std::wstring phase = w.pomoBreak ? L"休息中" : L"专注中";
        float pw = p.tw(phase, 12, true);
        p.ellipse(x + W0 / 2 - pw / 2 - 10, y + 12, 3.5f, 3.5f, th.accent);
        p.text(phase, x + W0 / 2 - pw / 2, y + 2, pw + 4, 20, 12, th.accent, 0, true);
        float numH = std::clamp((H0 - 96) * 0.62f, 38.f, 68.f);
        float numY = y + 22;
        p.text(fmt(L"%02lld:%02lld", (long long)(remain / 60), (long long)(remain % 60)), x, numY, W0, numH,
            (std::min)(48.f, numH * 0.82f), th.text, 1, true, L"Bahnschrift");
        float barY = numY + numH + 2;
        drawBar(p, x + 8, barY, W0 - 16, 6, total > 0 ? 1.f - (float)remain / (float)total : 0,
            w.pomoBreak ? th.accent : th.accent, th.inset);
        float by = y + H0 - 36;
        if (H0 > 155) p.text(fmt(L"专注 %d 分钟 · 休息 %d 分钟", w.minutes, w.breakMinutes), x, barY + 12, W0, 18, 11, th.muted, 1);
        if (H0 > 180) p.text(fmt(L"已完成 %d 个番茄", w.pomoDone), x, by - 20, W0, 18, 11, th.muted, 1);
        float gap = 6, bw = (W0 - gap * 2) / 3;
        drawBtn(p, *this, Rect{ x, by, bw, 32 }, w.running ? L"暂停" : L"开始", P_ + L"pomo", true);
        drawBtn(p, *this, Rect{ x + bw + gap, by, bw, 32 }, L"跳过", P_ + L"pomoskip");
        drawBtn(p, *this, Rect{ x + (bw + gap) * 2, by, bw, 32 }, L"重置", P_ + L"pomoreset");
    } else if (w.kind == L"VolumeMixer") {
        if (!vol.ok) { p.text(L"无法读取音频设备", x, y, W0, H0, 12, th.muted, 1); }
        else {
            float ry = y;
            p.text(L"\uE767", x, ry, 22, 26, 13, th.accent, 1, false, L"Segoe Fluent Icons");
            Rect sl{ x + 26, ry + 8, W0 - 26 - 84, 10 }; float t = std::clamp(vol.master, 0.f, 1.f);
            p.round(sl.x, sl.y, sl.w, sl.h, 5, th.inset); p.round(sl.x, sl.y, (std::max)(10.f, sl.w * t), sl.h, 5, vol.muted ? th.muted : th.accent);
            p.ellipse(sl.x + sl.w * t, sl.y + 5, 6, 6, th.text);
            hot(Rect{ sl.x - 4, sl.y - 8, sl.w + 8, 26 }, L"vol:master");
            p.text(fmt(L"%.0f%%", t * 100), sl.x + sl.w + 6, ry, 40, 26, 12, th.text, 2);
            Rect mb{ x + W0 - 34, ry + 1, 32, 24 }; std::wstring mc = P_ + L"mute";
            p.round(mb.x, mb.y, mb.w, mb.h, 6, hovered(mc) ? th.hover : th.inset); p.text(vol.muted ? L"\uE74F" : L"\uE767", mb.x, mb.y, mb.w, mb.h, 11, vol.muted ? 0xFFFF8A80 : th.text, 1, false, L"Segoe Fluent Icons"); hot(mb, mc);
            // sessions
            std::vector<VolSession> list; for (auto& s : vol.sessions) { bool dup = false; for (auto& q : list) if (q.pid == s.pid) dup = true; if (!dup) list.push_back(s); }
            float sy = y + 32; int rows = (int)((H0 - 34) / 28);
            float nameW = W0 < 280 ? 78.f : 108.f;
            for (int i = 0; i < (int)list.size() && i < rows; ++i) {
                auto& s = list[i]; float t2 = std::clamp(s.volume, 0.f, 1.f);
                if (!s.exe.empty()) { auto bmp = iconFor(s.exe); if (bmp) p.image(bmp.get(), x, sy + 4, 16, 16); }
                p.text(s.name, x + 20, sy, nameW - 24, 24, 11, th.muted, 0);
                float slW = (std::max)(24.f, W0 - nameW - 4 - 78);
                Rect sl2{ x + nameW + 4, sy + 7, slW, 10 };
                p.round(sl2.x, sl2.y, sl2.w, sl2.h, 5, th.inset); p.round(sl2.x, sl2.y, (std::max)(10.f, sl2.w * t2), sl2.h, 5, s.muted ? th.muted : th.accent);
                p.ellipse(sl2.x + sl2.w * t2, sl2.y + 5, 5, 5, th.text);
                hot(Rect{ sl2.x - 4, sl2.y - 7, sl2.w + 8, 24 }, L"vol:" + std::to_wstring(s.pid));
                p.text(fmt(L"%.0f%%", t2 * 100), sl2.x + sl2.w + 4, sy, 36, 24, 11, th.text, 2);
                Rect sb{ x + W0 - 28, sy + 1, 26, 22 }; std::wstring sc = P_ + L"appmute:" + std::to_wstring(s.pid);
                p.round(sb.x, sb.y, sb.w, sb.h, 6, hovered(sc) ? th.hover : th.inset); p.text(s.muted ? L"\uE74F" : L"\uE767", sb.x, sb.y, sb.w, sb.h, 10, s.muted ? 0xFFFF8A80 : th.text, 1, false, L"Segoe Fluent Icons"); hot(sb, sc);
                sy += 28;
            }
            if (list.empty()) p.text(L"暂无正在播放声音的应用", x, y + 38, W0, 24, 11, th.muted, 0);
        }
    } else if (w.kind == L"Network") {
        p.text(L"↓ " + fmtRate(metrics.netDown), x, y, W0 / 2, 30, 20, th.accent, 0, true, L"Bahnschrift");
        p.text(L"↑ " + fmtRate(metrics.netUp), x + W0 / 2, y, W0 / 2, 30, 20, th.muted, 2, true, L"Bahnschrift");
        float gh = (std::min)(46.f, H0 - 56); if (gh < 12) gh = 12;
        float gx = x, gy = y + 36, gw = W0;
        p.round(gx, gy, gw, gh, 8, th.inset);
        int n = (int)w.hist.size();
        if (n > 1) {
            double mx = 1; for (int v : w.hist) if (v > mx) mx = v; for (int v : w.histUp) if (v > mx) mx = v;
            auto line = [&](const std::vector<int>& data, Gdiplus::ARGB col, float sw, Gdiplus::ARGB fill) {
                int m = (int)data.size(); if (m < 2) return;
                Gdiplus::PointF pts[64]; int cnt = (std::min)(m, 64);
                for (int i = 0; i < cnt; ++i) {
                    float px = gx + 4 + (gw - 8) * i / 63.f;
                    float pv = (float)(log(1.0 + data[m - cnt + i]) / log(1.0 + mx));
                    pts[i] = Gdiplus::PointF(px, gy + gh - 4 - (gh - 8) * pv);
                }
                if (fill) {
                    Gdiplus::GraphicsPath area; area.AddLines(pts, cnt);
                    area.AddLine(pts[cnt - 1].X, pts[cnt - 1].Y, pts[cnt - 1].X, gy + gh); area.AddLine(pts[cnt - 1].X, gy + gh, pts[0].X, gy + gh); area.CloseFigure();
                    Gdiplus::SolidBrush b(Gdiplus::Color((col & 0x00FFFFFF) | 0x22000000)); p.g->FillPath(&b, &area);
                }
                Gdiplus::GraphicsPath path; path.AddLines(pts, cnt); Gdiplus::Pen pen(Gdiplus::Color(col), sw); p.g->DrawPath(&pen, &path);
            };
            line(w.histUp, (th.muted & 0x00FFFFFF) | 0xB0000000, 1.2f, 0);
            line(w.hist, th.accent, 1.6f, 0x22000000);
        }
        p.text(metrics.ping >= 0 ? fmt(L"延迟 %.0f ms", metrics.ping) : L"延迟 —", x, gy + gh + 8, W0, 18, 12, th.muted, 0);
    } else if (w.kind == L"Counter") {
        p.text(L"记录次数 · 自动保存", x, y, W0, 18, 11.5f, th.muted, 1);
        p.text(std::to_wstring(w.count), x, y + 20, W0, (std::max)(36.f, H0 - 64), 48, th.text, 1, true, L"Bahnschrift");
        float bw = (std::min)(84.f, (W0 - 16) / 3), by = y + H0 - 36, bx = x + (W0 - bw * 3 - 16) / 2;
        drawBtn(p, *this, Rect{ bx, by, bw, 32 }, L"− 1", P_ + L"cnt:-1"); drawBtn(p, *this, Rect{ bx + bw + 8, by, bw, 32 }, L"归零", P_ + L"cnt:0"); drawBtn(p, *this, Rect{ bx + (bw + 8) * 2, by, bw, 32 }, L"＋ 1", P_ + L"cnt:1", true);
        if (H0 > 170) p.text(L"关闭程序后仍保留数字", x, by - 20, W0, 16, 10.5f, th.muted, 1);
    } else if (w.kind == L"Countdown") {
        int64_t total = (int64_t)w.minutes * 60, elapsed = w.tAccum + (w.running ? (nowMs() - w.tStart) / 1000 : 0);
        int64_t remain = (std::max)((int64_t)0, total - elapsed);
        p.text(L"专注当下", x, y, W0, 18, 11.5f, th.accent, 1);
        p.text(remain == 0 ? L"时间到！" : fmt(L"%02lld:%02lld", (long long)(remain / 60), (long long)(remain % 60)), x, y + 20, W0, (std::max)(36.f, H0 - 68), 44, remain == 0 ? th.accent : th.text, 1, true, L"Bahnschrift");
        p.text(fmt(L"倒计时 %d 分钟", w.minutes), x, y + H0 - 60, W0, 18, 11, th.muted, 1);
        float by = y + H0 - 36; drawBtn(p, *this, Rect{ x, by, (W0 - 8) / 2, 32 }, w.running ? L"暂停" : L"开始", P_ + L"cd", true); drawBtn(p, *this, Rect{ x + (W0 - 8) / 2 + 8, by, (W0 - 8) / 2, 32 }, L"重置", P_ + L"cdreset");
    } else if (w.kind == L"Stopwatch") {
        int64_t ms = w.tAccum + (w.running ? nowMs() - w.tStart : 0);
        p.text(L"记录每一刻", x, y, W0, 18, 11.5f, th.accent, 1);
        p.text(fmt(L"%02lld:%02lld.%lld", (long long)(ms / 60000), (long long)(ms / 1000 % 60), (long long)(ms / 100 % 10)), x, y + 20, W0, (std::max)(36.f, H0 - 64), 44, th.text, 1, true, L"Bahnschrift");
        float by = y + H0 - 36; drawBtn(p, *this, Rect{ x, by, (W0 - 8) / 2, 32 }, w.running ? L"暂停" : L"开始", P_ + L"sw", true); drawBtn(p, *this, Rect{ x + (W0 - 8) / 2 + 8, by, (W0 - 8) / 2, 32 }, L"重置", P_ + L"swreset");
    } else if (w.kind == L"EventCountdown") {
        int ey = 0, em = 0, ed = 0;
        if (w.eventDate.empty() || !parseDate(w.eventDate, ey, em, ed)) {
            p.text(L"设置一个值得期待的日子", x, y, W0, H0 - 40, 12, th.muted, 1);
            drawBtn(p, *this, Rect{ x + W0 / 2 - 50, y + H0 - 40, 100, 30 }, L"设置日期", P_ + L"event", true);
        } else {
            SYSTEMTIME t; GetLocalTime(&t); FILETIME f1, f2; SYSTEMTIME s1{ 0, 0, 0, (WORD)ed, (WORD)em, (WORD)ey, 0, 0 };
            SYSTEMTIME s2{ 0, 0, 0, t.wDay, t.wMonth, t.wYear, 0, 0 }; SystemTimeToFileTime(&s1, &f1); SystemTimeToFileTime(&s2, &f2);
            int64_t diff = ((int64_t)f1.dwHighDateTime << 32 | f1.dwLowDateTime) - ((int64_t)f2.dwHighDateTime << 32 | f2.dwLowDateTime);
            int64_t days = diff / 864000000000LL;
            p.text(w.eventTitle, x + 2, y, W0, 22, 14, th.muted, 0);
            std::wstring big = days > 0 ? std::to_wstring(days) : days == 0 ? L"0" : std::to_wstring(-days);
            p.text(big, x, y + 20, W0, 52, 40, th.text, 0, true, L"Segoe UI Variable Display");
            p.text(days > 0 ? L"天后到来" : days == 0 ? L"就是今天" : L"天前", x + 2, y + 70, W0, 20, 13, th.accent, 0);
            p.text(w.eventDate, x + 2, y + 92, W0, 18, 11, th.muted, 0);
            hot(c, P_ + L"event");
        }
    } else if (w.kind == L"BluetoothBattery") {
        // header: title + refresh (mirrors the original WPF layout)
        p.text(L"蓝牙设备电量", x, y, W0 - 66, 28, 13, th.muted, 0);
        drawBtn(p, *this, Rect{ x + W0 - 58, y + 1, 58, 26 }, L"刷新", P_ + L"btrefresh");
        float ly = y + 34;
        if (btDevices.empty()) {
            p.text(L"\uE702", x, ly + 14, W0, 36, 26, th.muted, 1, false, L"Segoe Fluent Icons");
            p.text(L"未发现已连接的蓝牙设备", x, ly + 54, W0, 22, 13, th.text, 1);
        } else {
            int maxRows = (std::max)(1, (int)((H0 - 34 + 4) / 42));
            for (int i = 0; i < (int)btDevices.size() && i < maxRows; ++i) {
                auto& d = btDevices[i]; float ry = ly + i * 42;
                Gdiplus::ARGB col = d.pct < 20 ? 0xFFFF8A80 : th.accent;
                p.text(d.name, x, ry, W0 - 52, 22, 13, th.text, 0);
                p.text(fmt(L"%d%%", d.pct), x + W0 - 48, ry, 48, 22, 13, col, 2, true);
                drawBar(p, x, ry + 26, W0, 5, d.pct / 100.f, col, th.line);
            }
        }
    } else if (w.kind == L"Brightness") {
        // Screen brightness display with optional ±10% adjustment (DDC/CI or WMI).
        bool ok = brightness.ok && brightness.pct >= 0;
        int pct = ok ? std::clamp(brightness.pct, 0, 100) : 0;
        if (!ok) {
            p.round(x, y + 18, 56, 56, 14, th.inset, th.line);
            p.text(L"\uE706", x, y + 18, 56, 56, 26, th.muted, 1, false, L"Segoe Fluent Icons");
            p.text(L"无法读取屏幕亮度", x, y + 88, W0, 24, 14, th.text, 0, true);
            p.text(L"当前显示器需支持 DDC/CI", x, y + 114, W0, 20, 11, th.muted, 0);
            drawBtn(p, *this, Rect{ x + W0 / 2 - 44, y + H0 - 38, 88, 30 }, L"重试", P_ + L"brrefresh");
        } else {
            p.round(x, y + 2, 44, 44, 12, th.inset, th.line);
            p.text(L"\uE706", x, y + 2, 44, 44, 22, th.accent, 1, false, L"Segoe Fluent Icons");
            p.text(fmt(L"%d%%", pct), x + 54, y - 2, W0 - 130, 52, 40, th.text, 0, true, L"Bahnschrift");
            if (!brightness.method.empty())
                p.text(brightness.method, x + W0 - 72, y + 6, 72, 22, 10, th.muted, 2, true);
            p.text(brightness.monitor, x + 54, y + 44, W0 - 58, 18, 11, th.muted, 0);
            float by = y + 70, bh = 10;
            p.round(x, by, W0, bh, bh / 2, th.inset);
            p.round(x, by, (std::max)(bh * 0.6f, W0 * pct / 100.f), bh, bh / 2, th.accent);
            p.ellipse(x + W0 * pct / 100.f, by + bh / 2, 7, 7, th.text);
            for (int t = 25; t <= 75; t += 25) p.line(x + W0 * t / 100.f, by + bh + 4, x + W0 * t / 100.f, by + bh + 8, th.line, 1);
            if (brightness.canSet) hot(Rect{ x - 4, by - 8, W0 + 8, bh + 16 }, P_ + L"brbar");
            p.text(fmt(L"范围 %d – %d", brightness.min, brightness.max), x, by + 14, W0 / 2, 18, 10.5f, th.muted, 0);
            p.text(brightness.canSet ? L"点击亮度条或按钮调节" : L"只读", x + W0 / 2, by + 14, W0 / 2, 18, 10.5f, th.muted, 2);
            float fb = y + H0 - 36;
            if (brightness.canSet) {
                float bw = (std::min)(62.f, (W0 - 30) / 3);
                drawBtn(p, *this, Rect{ x, fb, bw, 32 }, L"−", P_ + L"br:-10");
                drawBtn(p, *this, Rect{ x + bw + 8, fb, bw, 32 }, L"＋", P_ + L"br:10", true);
                drawBtn(p, *this, Rect{ x + (bw + 8) * 2, fb, W0 - (bw + 8) * 2, 32 }, L"刷新", P_ + L"brrefresh");
            } else drawBtn(p, *this, Rect{ x + W0 / 2 - 44, fb, 88, 30 }, L"刷新", P_ + L"brrefresh");
        }
    } else if (w.kind == L"AiUsage") {
        p.text(L"AI 用量", x, y, W0, H0, 13, th.muted, 1);
    }
    p.unclip();
}

void App::widgetClick(Widget& w, int idx, const std::wstring& sub, float cx, float cy) {
    std::wstring P_ = L"w:" + std::to_wstring(idx) + L":";
    if (sub == L"edit") { openDialog(DLG_NOTE, idx); return; }
    if (sub == L"todoadd") { openDialog(DLG_TODO, idx); return; }
    if (sub.rfind(L"todo:", 0) == 0) { int j = _wtoi(sub.c_str() + 5); if (j >= 0 && j < (int)w.tasks.size()) { w.tasks[j].done = !w.tasks[j].done; saveSettingsNow(); invalidate(); } return; }
    if (sub == L"city") { openDialog(DLG_CITY, idx); return; }
    if (sub == L"event") { openDialog(DLG_EVENT, idx); return; }
    if (sub == L"retry") { w.wBusy = false; w.wErr.clear(); requestWeather(idx); invalidate(); return; }
    if (sub == L"mtoggle") { mediaCommand(1); return; }
    if (sub == L"btrefresh") { btSetActive(true); invalidate(); return; }
    if (sub == L"brrefresh" || sub == L"brbar" || sub.rfind(L"br:", 0) == 0) {
        auto dls = displayList();
        const DisplayInfo* d = displayById(dls, st.displayId);
        if (!d) for (auto& x : dls) if (x.primary) { d = &x; break; }
        if (sub == L"brbar") {
            float s; Rect f = widgetRect(idx, s); Rect c{ f.x + 14, f.y + 34, f.w - 28, f.h - 48 };
            int pct = (int)std::lround((cx - c.x) / (std::max)(1.f, c.w) * 100.f);
            brightnessSet(pct, d);
        } else if (sub.rfind(L"br:", 0) == 0) {
            int delta = _wtoi(sub.c_str() + 3);
            int cur = brightness.ok && brightness.pct >= 0 ? brightness.pct : 50;
            brightnessSet(cur + delta, d);
        }
        lastBright = nowMs();
        brightness = brightnessRead(d);
        invalidate();
        return;
    }
    if (sub == L"mnext") { mediaCommand(2); return; }
    if (sub == L"mprev") { mediaCommand(3); return; }
    if (sub == L"cal:-1" || sub == L"cal:1") { if (w.calY == 0) { SYSTEMTIME t; GetLocalTime(&t); w.calY = t.wYear; w.calM = t.wMonth; } w.calM += sub == L"cal:-1" ? -1 : 1; if (w.calM < 1) { w.calM = 12; w.calY--; } if (w.calM > 12) { w.calM = 1; w.calY++; } invalidate(); return; }
    if (sub == L"pomo") { if (!w.running) { w.running = true; w.tStart = nowMs(); } else { w.tAccum += nowMs() - w.tStart; w.running = false; } invalidate(); return; }
    if (sub == L"pomoskip") { w.pomoBreak = !w.pomoBreak; w.tAccum = 0; if (w.running) w.tStart = nowMs(); invalidate(); return; }
    if (sub == L"pomoreset") { w.running = false; w.tAccum = 0; w.pomoBreak = false; w.pomoDone = 0; invalidate(); return; }
    if (sub == L"cd") { if (!w.running) { w.running = true; w.tStart = nowMs(); } else { w.tAccum += nowMs() - w.tStart; w.running = false; } invalidate(); return; }
    if (sub == L"cdreset") { w.running = false; w.tAccum = 0; invalidate(); return; }
    if (sub == L"sw") { if (!w.running) { w.running = true; w.tStart = nowMs(); } else { w.tAccum += nowMs() - w.tStart; w.running = false; } invalidate(); return; }
    if (sub == L"swreset") { w.running = false; w.tAccum = 0; invalidate(); return; }
    if (sub.rfind(L"cnt:", 0) == 0) { int d = _wtoi(sub.c_str() + 4); if (d == 0) w.count = 0; else w.count = std::clamp(w.count + d, -999999, 999999); saveSettingsNow(); invalidate(); return; }
    if (sub == L"mute") { volSetMasterMute(!vol.muted); vol = volRead(); lastVol = nowMs(); invalidate(); return; }
    if (sub.rfind(L"appmute:", 0) == 0) { unsigned long pid = (unsigned long)_wtoi(sub.c_str() + 8); volToggleSessionMute(pid); vol = volRead(); lastVol = nowMs(); invalidate(); return; }
    if (sub.rfind(L"run:", 0) == 0) { std::wstring sid = sub.substr(4); for (int i = 0; i < (int)shortcuts.size(); ++i) if (shortcuts[i].id == sid) { runShortcut(i); return; } return; }
    if (sub == L"addweb") { openDialog(DLG_WEBSITE, -2, L"日常"); return; }
    if (sub == L"addscfile") { openDialog(DLG_SHORTCUT, -1, L"日常"); return; }
    if (sub == L"addsc") { setPage(PG_SHORTCUTS); return; }
}

void App::widgetTimer(Widget& w, int idx) {
    int64_t now = nowMs();
    if (w.kind == L"Pomodoro" && w.running) {
        int64_t total = (int64_t)(w.pomoBreak ? w.breakMinutes : w.minutes) * 60;
        if (w.tAccum + (now - w.tStart) / 1000 >= total) {
            if (!w.pomoBreak) w.pomoDone++;
            w.pomoBreak = !w.pomoBreak; w.tAccum = 0; w.tStart = now;
        }
    }
    if (w.kind == L"Countdown" && w.running) {
        int64_t total = (int64_t)w.minutes * 60;
        if (w.tAccum + (now - w.tStart) / 1000 >= total) { w.running = false; w.tAccum = 0; toast(L"倒计时结束"); }
    }
    if (w.kind == L"Weather" && w.hasLoc && !w.wBusy && (!w.wOk || now - w.wStamp > 15 * 60 * 1000)) requestWeather(idx);
    if (w.kind == L"Network") { w.hist.push_back((int)(metrics.netDown > 1e12 ? 1e12 : metrics.netDown)); if (w.hist.size() > 60) w.hist.erase(w.hist.begin()); w.histUp.push_back((int)(metrics.netUp > 1e12 ? 1e12 : metrics.netUp)); if (w.histUp.size() > 60) w.histUp.erase(w.histUp.begin()); }
}
