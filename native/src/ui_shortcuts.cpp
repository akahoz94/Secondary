// Shortcuts page (launchpad).
#include "app.h"
#include <algorithm>
#include <map>

static const wchar_t* KIND_TITLE_SC(const std::wstring& k) { return k == L"Open" ? L"打开" : k == L"Wait" ? L"等待" : k == L"Hotkey" ? L"热键" : L"脚本"; }

void App::paintShortcuts(P& p, Rect area) {
    p.text(L"Q U I C K   L A U N C H", area.x, area.y, 400, 18, 10, th.muted);
    p.text(L"快捷启动", area.x, area.y + 16, 320, 44, 32, th.text, 0, true);
    p.text(L"搜索", W - 24 - 280 - 54, 52 + 14, 40, 36, 12, th.muted, 2);
    p.round(W - 24 - 280 - 6, 52 + 14, 280, 36, 9, dark ? 0xFF202C3C : 0xFFF7F1E3, th.line);
    // toolbar
    float ty = area.y + 72;
    button(p, Rect{ area.x, ty, 120, 38 }, L"＋ 添加网址", L"sc:addweb", 1, 13.5f);
    button(p, Rect{ area.x + 130, ty, 96, 38 }, L"＋ 添加", L"sc:add", 0, 13.5f);
    button(p, Rect{ area.x + 236, ty, 138, 38 }, st.scLayoutHorizontal ? L"分组：横向 ↔" : L"分组：纵向 ↕", L"sc:layout", 0, 13.f);
    button(p, Rect{ area.x + 384, ty, 104, 38 }, L"导出设置", L"sc:export", 0, 13.f);
    button(p, Rect{ area.x + 498, ty, 104, 38 }, L"导入设置", L"sc:import", 0, 13.f);
    p.text(fmt(L"共 %d 个快捷方式", (int)shortcuts.size()), area.x + 616, ty, 280, 38, 12, th.muted, 0);

    float listTop = ty + 54; float listH = area.y + area.h - listTop;
    Rect list{ area.x, listTop, area.w, listH };
    p.clip(list);

    // filter + group
    std::vector<int> visible;
    for (int i = 0; i < (int)shortcuts.size(); ++i) {
        if (!search.empty()) {
            std::wstring q = lower(search), name = lower(shortcuts[i].name), grp = lower(shortcuts[i].group);
            std::wstring tgt = shortcuts[i].steps.empty() ? L"" : lower(shortcuts[i].steps[0].target);
            if (name.find(q) == std::wstring::npos && grp.find(q) == std::wstring::npos && tgt.find(q) == std::wstring::npos) continue;
        }
        visible.push_back(i);
    }
    std::vector<std::wstring> groupOrder; std::map<std::wstring, std::vector<int>> groups;
    for (int i : visible) { auto& g = shortcuts[i].group; if (!groups.count(g)) groupOrder.push_back(g); groups[g].push_back(i); }
    int cols = st.scLayoutHorizontal ? (std::max)(2, (int)((area.w + 12) / 244)) : 1;
    float gap = 12; float tw = (area.w - gap * (cols - 1)) / cols, thh = 64;
    float totalH = 0;
    for (auto& g : groupOrder) { totalH += 30 + ((int)groups[g].size() + cols - 1) / cols * (thh + gap) + 12; }
    scrollMax = (std::max)(0.f, totalH - listH + 12);
    if (scrollTarget > scrollMax) scrollTarget = scrollMax; if (scroll > scrollMax) scroll = scrollMax;
    scroll = scrollTarget;

    float y = listTop - scroll;
    if (visible.empty()) {
        std::wstring msg = shortcuts.empty() ? L"还没有快捷方式" : L"没有匹配的快捷方式";
        p.text(msg, area.x, listTop + listH / 2 - 20, area.w, 40, 14, th.muted, 1);
    }
    for (auto& g : groupOrder) {
        if (y + 30 > listTop - 40 && y < listTop + listH) p.text(g, area.x + 2, y, 300, 24, 13, th.accent, 0, true);
        y += 30;
        auto& idxs = groups[g];
        for (int k = 0; k < (int)idxs.size(); ++k) {
            int i = idxs[k]; float tx = area.x + (k % cols) * (tw + gap), tyy = y + (k / cols) * (thh + gap);
            if (tyy + thh > listTop - 8 && tyy < listTop + listH + 8) {
                std::wstring rc = L"sctile:" + std::to_wstring(i), rcm = L"sc:run:" + std::to_wstring(i);
                bool hov = hovered(rcm);
                p.card(tx, tyy, tw, thh, 12, th, hov);
                bool web = !shortcuts[i].steps.empty() && (startsWith(lower(shortcuts[i].steps[0].target), L"http://") || startsWith(lower(shortcuts[i].steps[0].target), L"https://"));
                Rect ib{ tx + 12, tyy + 14, 36, 36 };
                std::wstring target = shortcuts[i].steps.empty() ? L"" : shortcuts[i].steps[0].target;
                p.round(ib.x, ib.y, ib.w, ib.h, 10, th.inset, th.line);
                if (!drawIcon(p, target, ib, 6))
                    p.text(web ? L"\uE774" : L"\uE8A7", ib.x, ib.y, ib.w, ib.h, 15, th.accent, 1, false, L"Segoe Fluent Icons");
                p.text(shortcuts[i].name, tx + 58, tyy + 11, tw - 70, 22, 14, th.text, 0, true);
                std::wstring sub = shortcuts[i].steps.empty() ? L"" : shortcuts[i].steps[0].target;
                if (sub.size() > 46) sub = sub.substr(0, 44) + L"…";
                p.text(sub, tx + 58, tyy + 34, tw - 70, 18, 11, th.muted, 0);
                hot(Rect{ tx, tyy, tw, thh }, rc); hot(Rect{ tx, tyy, tw, thh }, rcm);
            }
        }
        y += ((int)idxs.size() + cols - 1) / cols * (thh + gap) + 12;
    }
    p.unclip();
    // scrollbar
    if (scrollMax > 1) {
        float trackH = listH - 8, thumbH = (std::max)(30.f, trackH * listH / (listH + scrollMax));
        float ty2 = listTop + 4 + (trackH - thumbH) * (scroll / scrollMax);
        p.round(area.x + area.w - 5, listTop + 4, 4, trackH, 2, th.inset); p.round(area.x + area.w - 5, ty2, 4, thumbH, 2, th.muted);
    }
}
