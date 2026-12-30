// Settings page.
#include "app.h"
#include <algorithm>

static void card(P& p, const Theme& th, float x, float y, float w, float h, const std::wstring& title) {
    p.text(title, x + 4, y, 300, 22, 13, th.muted, 0, true);
    p.card(x, y + 26, w, h, 16, th);
}
// Select by command, not by display label: theme settings are "System"/"Dark"/"Light"
// while the labels are Chinese, so comparing labels would never highlight anything.
static void segmented(P& p, App& a, float x, float y, float w, float h, const std::vector<std::pair<std::wstring, std::wstring>>& opts, const std::wstring& currentCmd) {
    p.round(x, y, w, h, 9, a.th.inset, a.th.line, 1);
    float sw = (w - 4) / (float)opts.size();
    for (int i = 0; i < (int)opts.size(); ++i) {
        bool sel = opts[i].second == currentCmd; std::wstring cmd = opts[i].second; Rect r{ x + 2 + i * sw, y + 2, sw, h - 4 };
        // Solid accent pill for the active option, so the click has an unmistakable selected state.
        Gdiplus::ARGB selFill = a.th.accent;                                    // 浅蓝 / 墨棕
        Gdiplus::ARGB selText = a.dark ? a.th.canvas : 0xFFFFFAF0;              // 高对比反色文字
        if (sel) p.round(r.x, r.y, r.w, r.h, 7, a.pressed(cmd) ? (a.dark ? 0xFF8FB0D0 : 0xFF665744) : selFill, 0, 0);
        else if (a.pressed(cmd)) p.round(r.x, r.y, r.w, r.h, 7, a.dark ? 0xFF425365 : a.th.line);
        else if (a.hovered(cmd)) p.round(r.x, r.y, r.w, r.h, 7, a.th.hover);
        p.text(opts[i].first, r.x, r.y, r.w, r.h, 12.5f, sel ? selText : a.th.muted, 1, sel); a.hot(r, cmd);
    }
}

void App::paintSettings(P& p, Rect area) {
    p.text(L"S E T T I N G S", area.x, area.y, 300, 18, 10, th.muted);
    p.text(L"设置", area.x, area.y + 16, 300, 42, 30, th.text, 0, true);

    float listTop = area.y + 70, listH = area.y + area.h - listTop;
    Rect list{ area.x, listTop, area.w, listH };
    p.clip(list);
    float x = area.x, w = area.w, y = listTop - scroll;
    // 外观
    card(p, th, x, y, w, 182, L"外观");
    float ry = y + 40;
    p.text(L"主题", x + 20, ry, 160, 36, 14, th.text); segmented(p, *this, x + w - 380, ry, 360, 36, { { L"跟随系统", L"set:theme:System" }, { L"深色", L"set:theme:Dark" }, { L"浅色", L"set:theme:Light" } }, std::wstring(L"set:theme:") + st.theme);
    ry += 40; p.text(L"导航栏大小", x + 20, ry, 160, 36, 14, th.text); segmented(p, *this, x + w - 380, ry, 360, 36, { { L"标准", L"set:navsize:Standard" }, { L"小", L"set:navsize:Small" } }, st.navSize == L"Small" ? L"set:navsize:Small" : L"set:navsize:Standard");
    ry += 40; p.text(L"导航栏位置", x + 20, ry, 160, 36, 14, th.text); segmented(p, *this, x + w - 380, ry, 360, 36, { { L"底部", L"set:navpos:Bottom" }, { L"顶部", L"set:navpos:Top" }, { L"左侧", L"set:navpos:Left" }, { L"右侧", L"set:navpos:Right" } }, std::wstring(L"set:navpos:") + st.navPos);
    ry += 40;
    p.text(L"常驻屏幕", x + 20, ry, 140, 36, 14, th.text);
    {
        Rect wr{ x + w - 464, ry, 76, 36 };
        bool wsel = !fullscreen;
        p.round(wr.x, wr.y, wr.w, wr.h, 7, wsel ? th.accent : (hovered(L"set:window") ? th.hover : th.inset), wsel ? 0 : th.line, 1);
        p.text(L"窗口模式", wr.x, wr.y, wr.w, wr.h, 11.5f, wsel ? (dark ? th.canvas : 0xFFFFFAF0) : th.muted, 1, wsel);
        hot(wr, L"set:window");
        auto dls = displayList();
        int n = (int)(std::min)(dls.size(), (size_t)4);
        float totalW = 360, gap = 6, bw = n > 0 ? (totalW - gap * (n - 1)) / n : totalW;
        std::wstring cur = st.displayId.empty() ? L"" : st.displayId;
        for (int i = 0; i < n; ++i) {
            Rect r{ x + w - 380 + i * (bw + gap), ry, bw, 36 };
            bool sel = fullscreen && cur == dls[i].id;
            std::wstring cmd = L"set:display:" + dls[i].id;
            bool hov = hovered(cmd);
            Gdiplus::ARGB selFill = th.accent, selText = dark ? th.canvas : 0xFFFFFAF0;
            Gdiplus::ARGB selSub = dark ? 0xB3FFFFFF : 0xCCEFE6D4;
            p.round(r.x, r.y, r.w, r.h, 7, sel ? selFill : (pressed(cmd) ? (dark ? 0xFF425365 : th.line) : (hov ? th.hover : th.inset)),
                sel ? 0 : th.line, 1);
            p.text(fmt(L"屏幕 %d%s", i + 1, dls[i].primary ? L" · 主屏" : L""), r.x + 6, r.y + 2, r.w - 12, 19, 11.5f, sel ? selText : th.muted, 1, sel);
            p.text(fmt(L"%d×%d", dls[i].w, dls[i].h), r.x + 6, r.y + 19, r.w - 12, 14, 9.f, sel ? selSub : th.muted, 1);
            hot(r, cmd);
        }
    }
    y += 26 + 182 + 12;

    // 启动
    card(p, th, x, y, w, 66, L"启动");
    p.text(L"开机启动", x + 20, y + 40, 100, 36, 14, th.text);
    p.text(L"登录后静默启动到系统托盘，不显示窗口", x + 130, y + 40, w - 420, 36, 12, th.muted);
    { bool on = startupEnabled(); std::wstring cmd = L"set:startup"; bool hov = hovered(cmd);
      p.text(on ? L"已开启" : L"已关闭", x + w - 190, y + 40, 80, 36, 12.5f, on ? th.text : th.muted, 2, on);
      Rect sw{ x + w - 98, y + 47, 44, 22 };
      p.round(sw.x, sw.y, sw.w, sw.h, 11, on ? (dark ? 0xFFA8C6E1 : 0xFF7A6A55) : th.inset, on ? 0 : th.line, 1);
      p.ellipse(on ? sw.x + 33 : sw.x + 11, sw.y + 11, 8, 8, on ? (dark ? 0xFF111B29 : 0xFFFFFAF0) : th.muted);
      hot(Rect{ sw.x - 110, y + 40, 158, 36 }, cmd); (void)hov; }
    y += 26 + 66 + 12;

    // 天气数据源
    card(p, th, x, y, w, 124, L"天气数据源");
    p.text(L"默认免密钥、国内直连 Open-Meteo；可选填入和风天气开发版 Key 固定使用国内和风源。",
        x + 20, y + 38, w - 40, 20, 12, th.muted);
    p.text(st.weatherKey.empty() ? L"当前：免密钥自动源" : L"当前：和风天气（已配置 Key）",
        x + 20, y + 62, w - 40, 20, 12, th.text);
    { Rect r{ x + 20, y + 88, 112, 34 }; std::wstring cmd = L"set:weatherkey";
      p.round(r.x, r.y, r.w, r.h, 9, hovered(cmd) ? th.hover : th.inset, th.line); p.text(L"设置 Key", r.x, r.y, r.w, r.h, 12, th.text, 1); hot(r, cmd); }
    if (!st.weatherKey.empty()) {
        Rect r{ x + 142, y + 88, 112, 34 }; std::wstring cmd = L"set:weatherclear";
        p.round(r.x, r.y, r.w, r.h, 9, hovered(cmd) ? th.hover : th.inset, th.line); p.text(L"清除 Key", r.x, r.y, r.w, r.h, 12, th.text, 1); hot(r, cmd);
    }
    y += 26 + 124 + 12;

    // 硬件传感
    card(p, th, x, y, w, 92, L"硬件传感");
    p.text(L"性能页实时读取 CPU / GPU 温度、使用率与硬盘传输速度（PDH / NVML），无需提权、不安装驱动。",
        x + 20, y + 38, w - 40, 40, 12, th.muted, 0, false, L"Microsoft YaHei UI", true);
    y += 26 + 92 + 12;

    // 语言
    card(p, th, x, y, w, 56, L"语言");
    p.text(L"简体中文", x + 20, y + 40, 200, 36, 14, th.text);
    y += 26 + 56 + 12;

    // 关于
    card(p, th, x, y, w, 134, L"关于");
    p.text(L"Secondary v2.0.0", x + 20, y + 38, 360, 24, 15, th.text, 0, true);
    p.text(fmt(L"内存占用：%.1f MB", memWS), x + 20, y + 62, w - 40, 18, 12, th.muted);
    p.text(L"数据目录：" + dataDir(), x + 20, y + 82, w - 40, 18, 12, th.muted);
    { Rect r{ x + 20, y + 110, 130, 34 }; std::wstring cmd = L"set:opendata"; p.round(r.x, r.y, r.w, r.h, 9, hovered(cmd) ? th.hover : th.inset, th.line); p.text(L"打开数据文件夹", r.x, r.y, r.w, r.h, 12, th.text, 1); hot(r, cmd); }
    { Rect r{ x + 162, y + 110, 110, 34 }; std::wstring cmd = L"set:exit"; p.round(r.x, r.y, r.w, r.h, 9, hovered(cmd) ? 0xFF5A2A2A : th.inset, th.line); p.text(L"退出 Secondary", r.x, r.y, r.w, r.h, 12, 0xFFFFB4AB, 1); hot(r, cmd); }
    y += 26 + 134 + 12;

    float totalH = (y + scroll) - listTop;
    scrollMax = (std::max)(0.f, totalH - listH + 12);
    if (scrollTarget > scrollMax) scrollTarget = scrollMax; scroll = scrollTarget;
    p.unclip();
    if (scrollMax > 1) {
        float trackH = listH - 8, thumbH = (std::max)(24.f, trackH * listH / (listH + scrollMax));
        float ty2 = listTop + 4 + (scroll / scrollMax) * (trackH - thumbH);
        p.round(area.x + area.w - 4, listTop + 4, 3, trackH, 1.5f, th.inset);
        p.round(area.x + area.w - 4, ty2, 3, thumbH, 1.5f, th.muted);
    }
}
