// Input routing, dialogs, popup menus and command handling.
#include "app.h"
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <thread>

static const wchar_t* KINDS[] = { L"Calendar", L"Note", L"Countdown", L"Stopwatch", L"Todo", L"Counter", L"TimeProgress", L"Media", L"Weather", L"EventCountdown", L"Shortcuts", L"Pomodoro", L"BluetoothBattery", L"Network", L"VolumeMixer", L"Brightness" };
static const wchar_t* KIND_TITLE[] = { L"日历", L"便签", L"倒计时", L"秒表", L"待办清单", L"计数器", L"时间进度", L"媒体", L"天气", L"倒数日", L"快捷方式", L"番茄钟", L"蓝牙电量", L"网络", L"音量合成器", L"屏幕亮度" };
const int KIND_COUNT = 16;

// Port of Secondary.Shared.WidgetGeometry.Resize / Snap (8-direction resize + alignment guides).
static Rect resizeWidgetBounded(const Rect& s, float dx, float dy, int edges, float cw, float ch) {
    float l = s.x, r = s.x + s.w, t = s.y, b = s.y + s.h;
    auto clampf = [](float v, float lo, float hi) { return (std::max)(lo, (std::min)(v, hi)); };
    if ((edges & 5) == 1) {
        float largest = (std::min)(r, WMAX_W), smallest = (std::min)(WMIN_W, largest);
        l = clampf(l + dx, r - largest, r - smallest);
    } else if ((edges & 5) == 4) {
        float largest = (std::min)(cw - l, WMAX_W), smallest = (std::min)(WMIN_W, largest);
        r = clampf(r + dx, l + smallest, l + largest);
    }
    if ((edges & 10) == 2) {
        float largest = (std::min)(b, WMAX_H), smallest = (std::min)(WMIN_H, largest);
        t = clampf(t + dy, b - largest, b - smallest);
    } else if ((edges & 10) == 8) {
        float largest = (std::min)(ch - t, WMAX_H), smallest = (std::min)(WMIN_H, largest);
        b = clampf(b + dy, t + smallest, t + largest);
    }
    return { l, t, (std::max)(0.f, r - l), (std::max)(0.f, b - t) };
}
struct SnapCand { float adj, guide; int targetPri, sourcePri; };
static void snapWidgetRect(Rect& b, int edges, bool moving, const std::vector<Rect>& peers,
                           float cw, float ch, float& outGX, float& outGY) {
    outGX = outGY = -1;
    constexpr float TOL = 8.f;
    auto axis = [&](bool horiz, float& guideOut) {
        std::vector<float> sources;
        float start = horiz ? b.x : b.y, len = horiz ? b.w : b.h, extent = horiz ? cw : ch;
        int hEdges = horiz ? (edges & 5) : (edges & 10);
        if (moving) { sources = { start, start + len / 2, start + len }; }
        else if (hEdges == (horiz ? 1 : 2)) sources = { start };
        else if (hEdges == (horiz ? 4 : 8)) sources = { start + len };
        if (sources.empty()) return;
        SnapCand best{ 0, 0, 99, 99 }; bool found = false;
        auto consider = [&](float coord, int targetPri) {
            if (coord < 0 || coord > extent) return;
            for (int i = 0; i < (int)sources.size(); ++i) {
                float adj = coord - sources[i];
                if (std::fabs(adj) > TOL) continue;
                bool allowed;
                if (moving) allowed = (horiz ? b.x + adj >= 0 && b.x + b.w + adj <= cw : b.y + adj >= 0 && b.y + b.h + adj <= ch);
                else {
                    if (horiz) {
                        if (hEdges == 1 && !(b.x + adj < b.x + b.w)) continue;
                        if (hEdges == 4 && !(b.x + b.w + adj > b.x)) continue;
                    } else {
                        if (hEdges == 2 && !(b.y + adj < b.y + b.h)) continue;
                        if (hEdges == 8 && !(b.y + b.h + adj > b.y)) continue;
                    }
                    Rect res = resizeWidgetBounded(b, horiz ? adj : 0, horiz ? 0 : adj, edges, cw, ch);
                    float actual = horiz ? (hEdges == 1 ? res.x : res.x + res.w) : (hEdges == 2 ? res.y : res.y + res.h);
                    allowed = std::fabs(actual - coord) < 1e-3f;
                }
                if (!allowed) continue;
                SnapCand c{ adj, coord, targetPri, i };
                bool better = !found || std::fabs(c.adj) < std::fabs(best.adj) - 1e-4f ||
                    (std::fabs(std::fabs(c.adj) - std::fabs(best.adj)) <= 1e-4f &&
                     (c.targetPri < best.targetPri || (c.targetPri == best.targetPri &&
                      (c.guide < best.guide || (c.guide == best.guide && c.sourcePri < best.sourcePri)))));
                if (better) { best = c; found = true; }
            }
        };
        consider(0, 0); consider(extent / 2, 0); consider(extent, 0);
        for (auto& pr : peers) {
            float ps = horiz ? pr.x : pr.y, pl = horiz ? pr.w : pr.h;
            consider(ps, 1); consider(ps + pl / 2, 1); consider(ps + pl, 1);
        }
        if (!found) return;
        guideOut = best.guide;
        if (moving) { if (horiz) { b.x += best.adj; } else { b.y += best.adj; } }
        else if (hEdges == (horiz ? 1 : 2)) { if (horiz) b.x += best.adj; else b.y += best.adj; }
        else if (hEdges == (horiz ? 4 : 8)) { if (horiz) b.w += best.adj; else b.h += best.adj; }
    };
    axis(true, outGX); axis(false, outGY);
}

static HFONT g_editFont = nullptr;
static HFONT editFont() {
    if (!g_editFont) { LOGFONTW lf{}; lf.lfHeight = -(int)lroundf(15 * app.dpi); lf.lfWeight = FW_NORMAL; wcscpy_s(lf.lfFaceName, L"Microsoft YaHei UI"); g_editFont = CreateFontIndirectW(&lf); }
    return g_editFont;
}

static int rowCount(int kind) {
    switch (kind) {
    case DLG_WEBSITE: return 3; case DLG_SHORTCUT: return 4;
    case DLG_CITY: case DLG_TODO: case DLG_NOTE: case DLG_WEATHERKEY: case DLG_CLOCKCOLOR: return 1;
    case DLG_EVENT: return 2; default: return 0;
    }
}
static const wchar_t* rowLabel(int kind, int i) {
    if (kind == DLG_WEBSITE) { static const wchar_t* l[] = { L"名称（留空取域名）", L"网址", L"分组" }; return l[i]; }
    if (kind == DLG_SHORTCUT) { static const wchar_t* l[] = { L"名称（留空取文件名）", L"目标：程序、文件、文件夹或网址", L"启动参数", L"分组" }; return l[i]; }
    if (kind == DLG_CITY) return L"城市（例如：长沙）";
    if (kind == DLG_TODO) return L"待办内容（最多 120 字）";
    if (kind == DLG_NOTE) return L"便签内容（Ctrl+Enter 保存）";
    if (kind == DLG_EVENT) { static const wchar_t* l[] = { L"事件名称", L"日期（YYYY-MM-DD）" }; return l[i]; }
    if (kind == DLG_WEATHERKEY) return L"和风天气开发版 Key（留空则使用免密钥 Open-Meteo）";
    if (kind == DLG_CLOCKCOLOR) return L"时钟颜色：Auto 或 #RRGGBB";
    return L"";
}
static Rect dialogEditRect(int kind, int i, const Rect& b) {
    if (kind == DLG_NOTE) return { b.x + 28, b.y + 92, b.w - 56, 210 };
    return { b.x + 28, b.y + 104 + i * 64 + 18, b.w - 56, 34 };
}
static float dialogHeight(int kind) {
    if (kind == DLG_CONFIRM) return 200;
    if (kind == DLG_NOTE) return 420;
    if (kind == DLG_WEBSITE) return 104 + 3 * 64 + 62;
    if (kind == DLG_SHORTCUT) return 104 + 4 * 64 + 62;
    if (kind == DLG_EVENT) return 104 + 2 * 64 + 62;
    return 104 + 64 + 62;
}
static float dialogWidth(int kind) { return kind == DLG_NOTE ? 600.f : kind == DLG_WEBSITE || kind == DLG_SHORTCUT || kind == DLG_EVENT ? 500.f : 440.f; }

void App::openDialog(int kind, int arg, const std::wstring& arg2) {
    closeDialog();
    dlg.kind = kind; dlg.arg = arg; dlg.arg2 = arg2; dlg.error.clear();
    dlg.field[0].clear(); dlg.field[1].clear(); dlg.field[2].clear(); dlg.field[3].clear();
    dlg.accept = kind == DLG_CONFIRM ? L"确认" : L"保存";
    if (kind == DLG_WEBSITE) { dlg.title = L"添加网址"; dlg.field[2] = arg2.empty() ? L"日常" : arg2; }
    else if (kind == DLG_SHORTCUT) {
        dlg.title = arg >= 0 ? L"编辑快捷方式" : L"添加快捷方式";
        if (arg >= 0 && arg < (int)shortcuts.size()) {
            auto& s = shortcuts[arg]; dlg.field[0] = s.name;
            if (!s.steps.empty()) { dlg.field[1] = s.steps[0].target; dlg.field[2] = s.steps[0].args; }
            dlg.field[3] = s.group;
        } else dlg.field[3] = arg2.empty() ? L"日常" : arg2;
    }
    else if (kind == DLG_WEATHERKEY) { dlg.title = L"天气数据源"; dlg.field[0] = st.weatherKey; }
    else if (kind == DLG_CLOCKCOLOR) { dlg.title = L"时钟颜色"; dlg.field[0] = st.clockColor; }
    else if (kind == DLG_CONFIRM) { dlg.title = L"请确认"; dlg.message = arg2; }
    else if (kind == DLG_CITY) { dlg.title = L"设置城市"; if (arg >= 0 && arg < (int)st.home.widgets.size()) dlg.field[0] = st.home.widgets[arg].city; }
    else if (kind == DLG_NOTE) { dlg.title = L"编辑便签"; if (arg >= 0 && arg < (int)st.home.widgets.size()) dlg.field[0] = st.home.widgets[arg].text; }
    else if (kind == DLG_TODO) { dlg.title = L"添加待办"; }
    else if (kind == DLG_EVENT) { dlg.title = L"设置倒数日"; if (arg >= 0 && arg < (int)st.home.widgets.size()) { dlg.field[0] = st.home.widgets[arg].eventTitle; dlg.field[1] = st.home.widgets[arg].eventDate; } }
    float w = dialogWidth(kind), h = dialogHeight(kind);
    dlg.box = { (W - w) / 2, (H - h) / 2, w, h };
    if (kind != DLG_CONFIRM) {
        int n = rowCount(kind);
        for (int i = 0; i < n; ++i) {
            Rect r = dialogEditRect(kind, i, dlg.box);
            HWND e = addEdit(dlg.field[i], r, kind == DLG_NOTE, 2000 + i);
            dlg.edits.push_back(e);
        }
        if (!dlg.edits.empty()) { SetFocus(dlg.edits[0]); SendMessageW(dlg.edits[0], EM_SETSEL, 0, -1); }
    }
    invalidate();
}
void App::layoutDialogEdits() {
    if (dlg.kind == DLG_NONE) return;
    int n = rowCount(dlg.kind);
    for (int i = 0; i < n && i < (int)dlg.edits.size(); ++i) {
        Rect r = dialogEditRect(dlg.kind, i, dlg.box);
        SetWindowPos(dlg.edits[i], nullptr, (int)lroundf((r.x + 8) * dpi), (int)lroundf((r.y + 4) * dpi), (int)lroundf((r.w - 16) * dpi), (int)lroundf((r.h - 8) * dpi), SWP_NOZORDER | SWP_NOACTIVATE);
    }
}
HWND App::addEdit(const std::wstring& text, Rect r, bool multiline, int id) {
    DWORD style = WS_CHILD | WS_VISIBLE | (multiline ? (ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN) : ES_AUTOHSCROLL);
    HWND e = CreateWindowExW(0, L"EDIT", text.c_str(), style, (int)lroundf((r.x + 8) * dpi), (int)lroundf((r.y + 4) * dpi), (int)lroundf((r.w - 16) * dpi), (int)lroundf((r.h - 8) * dpi), hwnd, (HMENU)(INT_PTR)id, inst, nullptr);
    if (e) { SendMessageW(e, WM_SETFONT, (WPARAM)editFont(), TRUE); editOldProc = (WNDPROC)SetWindowLongPtrW(e, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc); }
    return e;
}
std::wstring App::editText(HWND h) {
    if (!h) return L""; int n = GetWindowTextLengthW(h); if (n <= 0) return L"";
    std::wstring s(n + 1, 0); int got = GetWindowTextW(h, s.data(), n + 1); s.resize(got); return s;
}
void App::closeDialog() {
    for (auto e : dlg.edits) if (e) DestroyWindow(e);
    dlg.edits.clear(); dlg.kind = DLG_NONE; dlg.error.clear(); dlg.message.clear();
    invalidate();
}
void App::dialogCancel() { closeDialog(); }

void App::paintDialog(P& p) {
    p.rect(0, 0, (float)W, (float)H, 0x99000000);
    Rect b = dlg.box;
    p.card(b.x, b.y, b.w, b.h, 20, th);
    p.text(dlg.title, b.x + 28, b.y + 18, b.w - 56, 34, 20, th.text, 0, true);
    if (dlg.kind == DLG_CONFIRM && !dlg.message.empty())
        p.text(dlg.message, b.x + 28, b.y + 62, b.w - 56, b.h - 130, 13, th.muted, 0, false, L"Microsoft YaHei UI", true);
    int n = rowCount(dlg.kind);
    for (int i = 0; i < n; ++i) {
        Rect r = dialogEditRect(dlg.kind, i, b);
        p.text(rowLabel(dlg.kind, i), b.x + 28, r.y - 24, b.w - 56, 20, 12, th.muted, 0);
        p.round(r.x, r.y, r.w, r.h, 9, dark ? 0xFF202C3C : 0xFFF7F1E3, th.line);
    }
    if (!dlg.error.empty()) p.text(dlg.error, b.x + 28, b.y + b.h - 78, b.w - 56, 22, 12, 0xFFFF8A80, 0);
    float bw = 96, bh = 38, by = b.y + b.h - 56;
    button(p, Rect{ b.x + b.w - 28 - bw * 2 - 10, by, bw, bh }, L"取消", L"dlg:cancel", 0, 13.5f);
    button(p, Rect{ b.x + b.w - 28 - bw, by, bw, bh }, dlg.accept, L"dlg:ok", 1, 13.5f);
}

static bool isScheme(const std::wstring& s) {
    if (s.empty() || !isalpha((wint_t)s[0])) return false;
    for (size_t i = 1; i < s.size(); ++i) { if (s[i] == ':') return true; if (!isalnum((wint_t)s[i]) && s[i] != '+' && s[i] != '-' && s[i] != '.') return false; }
    return false;
}
static bool normalizeUrl(const std::wstring& raw, std::wstring& out, std::wstring& err) {
    std::wstring s = trim(raw);
    if (s.empty()) { err = L"请输入网址"; return false; }
    for (auto& c : s) if (iswspace(c)) { err = L"网址不能包含空格"; return false; }
    if (s.find(L"://") == std::wstring::npos && !isScheme(s)) s = L"https://" + s;
    size_t p = s.find(L"://"); if (p == std::wstring::npos) { err = L"只支持 http 或 https 网址"; return false; }
    std::wstring scheme = lower(s.substr(0, p));
    if (scheme != L"http" && scheme != L"https") { err = L"只支持 http 或 https 网址"; return false; }
    std::wstring rest = s.substr(p + 3);
    size_t cut = rest.find_first_of(L"/?#"); std::wstring host = cut == std::wstring::npos ? rest : rest.substr(0, cut);
    std::wstring tail = cut == std::wstring::npos ? L"/" : rest.substr(cut);
    if (host.empty()) { err = L"网址缺少域名"; return false; }
    for (auto c : host) if (c == L' ' || c == L'"' || c == L'<' || c == L'>') { err = L"域名不合法"; return false; }
    out = scheme + L"://" + host + tail; return true;
}
static std::wstring hostOf(const std::wstring& url) {
    size_t p = url.find(L"://"); if (p == std::wstring::npos) return L""; std::wstring rest = url.substr(p + 3);
    size_t cut = rest.find_first_of(L"/?#"); std::wstring host = cut == std::wstring::npos ? rest : rest.substr(0, cut);
    if (startsWith(lower(host), L"www.")) host = host.substr(4); return host;
}
static std::wstring baseName(const std::wstring& path) {
    std::wstring s = path; while (!s.empty() && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    auto p = s.find_last_of(L"\\/"); std::wstring n = p == std::wstring::npos ? s : s.substr(p + 1);
    auto d = n.find_last_of(L'.'); if (d != std::wstring::npos && d > 0) n = n.substr(0, d); return n;
}

void App::addWebsite(const std::wstring& name, const std::wstring& url, const std::wstring& group) {
    Shortcut s; s.id = newId(); s.name = name.empty() ? hostOf(url) : name; s.group = group.empty() ? L"日常" : group; s.icon = L"↗";
    Step stp; stp.kind = L"Open"; stp.target = url; s.steps.push_back(stp);
    shortcuts.push_back(s); saveShortcutsNow();
    iconFor(url);
}
void App::addShortcutEntry(const std::wstring& name, const std::wstring& target, const std::wstring& args, const std::wstring& group) {
    Shortcut s; s.id = newId(); s.name = name; s.group = group.empty() ? L"日常" : group; s.icon = L"↗";
    Step stp; stp.kind = L"Open"; stp.target = target; stp.args = args; s.steps.push_back(stp);
    shortcuts.push_back(s); saveShortcutsNow();
    iconFor(target);
}

// ---------- shortcut icons ----------
std::shared_ptr<Gdiplus::Bitmap> App::iconFor(const std::wstring& target) {
    if (target.empty()) return nullptr;
    auto it = iconCache.find(target);
    if (it != iconCache.end()) return it->second;
    if (iconPending.count(target)) return nullptr;
    if (isWebTarget(target)) {
        iconPending.insert(target);
        HWND h = hwnd; std::wstring t = target;
        std::thread([t, h]() {
            auto* r = new IconResult{ t, fetchFaviconBytes(t) };
            if (!PostMessageW(h, WM_ICON, 0, (LPARAM)r)) delete r;
        }).detach();
        return nullptr;
    }
    auto bmp = shellIconFor(target);
    iconCache[target] = bmp;
    trimIconCache();
    return bmp;
}
// Keeps the decoded-icon cache bounded (each bitmap is <= 48 px, so ~128 entries is well under 1 MB).
void App::trimIconCache() {
    if (iconCache.size() <= 128) return;
    for (auto it = iconCache.begin(); it != iconCache.end() && iconCache.size() > 96;) {
        if (iconPending.count(it->first)) { ++it; continue; }
        it = iconCache.erase(it);
    }
}
void App::prewarmIcons() {
    for (auto& s : shortcuts) if (!s.steps.empty()) iconFor(s.steps[0].target);
}
bool App::drawIcon(P& p, const std::wstring& target, const Rect& box, float pad) {
    auto bmp = iconFor(target);
    if (!bmp) return false;
    float side = (std::min)(box.w, box.h) - pad * 2;
    if (side < 6) side = 6;
    float ix = box.x + (box.w - side) / 2, iy = box.y + (box.h - side) / 2;
    float iw = side, ih = side;
    float bw = (float)bmp->GetWidth(), bh = (float)bmp->GetHeight();
    if (bw > 0 && bh > 0 && bw != bh) { // keep aspect ratio for non-square favicons
        if (bw > bh) { ih = side * bh / bw; iy = box.y + (box.h - ih) / 2; }
        else { iw = side * bw / bh; ix = box.x + (box.w - iw) / 2; }
    }
    p.image(bmp.get(), ix, iy, iw, ih);
    return true;
}

void App::dialogAccept() {
    if (dlg.kind == DLG_NONE) return;
    auto fld = [&](int i) { return i < (int)dlg.edits.size() ? editText(dlg.edits[i]) : dlg.field[i]; };
    if (dlg.kind == DLG_WEBSITE) {
        std::wstring url, err; if (!normalizeUrl(fld(1), url, err)) { dlg.error = err; invalidate(); return; }
        std::wstring name = trim(fld(0)), group = trim(fld(2)); if (name.empty()) name = hostOf(url); if (group.empty()) group = L"日常";
        for (auto& s : shortcuts) if (!s.steps.empty() && lower(s.steps[0].target) == lower(url)) { dlg.error = L"已有相同网址的快捷方式：" + s.name; invalidate(); return; }
        addWebsite(name, url, group); closeDialog(); toast(L"已添加网址：" + name); return;
    }
    if (dlg.kind == DLG_SHORTCUT) {
        std::wstring target = trim(fld(1)), args = trim(fld(2)), name = trim(fld(0)), group = trim(fld(3));
        if (target.empty()) { dlg.error = L"请输入目标"; invalidate(); return; }
        std::wstring low = lower(target);
        if (startsWith(low, L"http://") || startsWith(low, L"https://")) {
            std::wstring url, err; if (!normalizeUrl(target, url, err)) { dlg.error = err; invalidate(); return; }
            target = url; args.clear(); if (name.empty()) name = hostOf(url);
            for (auto& s : shortcuts) if (!s.steps.empty() && lower(s.steps[0].target) == lower(url)) { dlg.error = L"已有相同网址的快捷方式：" + s.name; invalidate(); return; }
        } else if (isScheme(target)) { dlg.error = L"只支持程序、文件、文件夹或 http/https 网址"; invalidate(); return; }
        else { if (name.empty()) name = baseName(target); }
        if (group.empty()) group = L"日常";
        int idx = dlg.arg;
        if (idx >= 0 && idx < (int)shortcuts.size()) {
            auto& s = shortcuts[idx]; s.name = name; s.group = group;
            if (s.steps.empty()) s.steps.push_back({});
            s.steps[0].kind = L"Open"; s.steps[0].target = target; s.steps[0].args = args;
            saveShortcutsNow(); closeDialog(); toast(L"已保存快捷方式：" + name); return;
        }
        addShortcutEntry(name, target, args, group); closeDialog(); toast(L"已添加快捷方式：" + name); return;
    }
    if (dlg.kind == DLG_WEATHERKEY) {
        st.weatherKey = trim(fld(0)); sysWeatherConfigure(st.weatherKey); saveSettingsNow();
        closeDialog(); toast(st.weatherKey.empty() ? L"已切回免密钥天气源" : L"已应用和风天气 Key"); return;
    }
    if (dlg.kind == DLG_CLOCKCOLOR) {
        std::wstring c = trim(fld(0));
        if (c.empty()) c = L"Auto";
        if (c != L"Auto" && c != L"auto") {
            if (c[0] == L'#') c = c.substr(1);
            if (c.size() != 6) { dlg.error = L"请输入 6 位十六进制颜色，或 Auto"; invalidate(); return; }
            for (wchar_t ch : c) if (!iswxdigit(ch)) { dlg.error = L"颜色格式不正确"; invalidate(); return; }
            c = L"#" + c;
        } else c = L"Auto";
        st.clockColor = c; saveSettingsNow(); closeDialog(); toast(L"已更新时钟颜色"); return;
    }
    if (dlg.kind == DLG_CONFIRM) {
        int action = dlg.arg, idx = _wtoi(dlg.arg2.c_str());
        closeDialog();
        if (action == 1 && idx >= 0 && idx < (int)shortcuts.size()) { std::wstring n = shortcuts[idx].name; shortcuts.erase(shortcuts.begin() + idx); saveShortcutsNow(); toast(L"已删除：" + n); }
        else if (action == 3 && idx >= 0 && idx < (int)st.home.widgets.size()) removeWidget(idx);
        else if (action == 4) { exiting = true; PostMessageW(hwnd, WM_CLOSE, 0, 0); }
        else if (action == 5) { st.weatherKey.clear(); sysWeatherConfigure(L""); saveSettingsNow(); toast(L"已清除和风天气 Key"); }
        else if (action == 6) {
            st.home.clockStyle = L"Digital"; st.home.size = 1; st.home.x = 0; st.home.y = .0184;
            st.home.use24 = true; st.home.showSeconds = true; st.home.showDate = true;
            st.home.background = L"Static"; st.home.mediaPath.clear(); st.clockColor = L"Auto";
            saveSettingsNow(); relayout(); toast(L"已恢复首页默认外观");
        }
        return;
    }
    if (dlg.kind == DLG_CITY) {
        std::wstring city = trim(fld(0)); if (city.empty()) { dlg.error = L"请输入城市名称"; invalidate(); return; }
        int idx = dlg.arg; closeDialog();
        if (idx >= 0 && idx < (int)st.home.widgets.size()) { st.home.widgets[idx].city = city; saveSettingsNow(); requestGeocode(idx, city); }
        return;
    }
    if (dlg.kind == DLG_NOTE) {
        int idx = dlg.arg; std::wstring text = fld(0); if (text.size() > 4000) text = text.substr(0, 4000);
        if (idx >= 0 && idx < (int)st.home.widgets.size()) { st.home.widgets[idx].text = text; saveSettingsNow(); }
        closeDialog(); return;
    }
    if (dlg.kind == DLG_TODO) {
        std::wstring text = trim(fld(0)); if (text.empty()) { dlg.error = L"请输入内容"; invalidate(); return; }
        if (text.size() > 120) text = text.substr(0, 120);
        int idx = dlg.arg;
        if (idx >= 0 && idx < (int)st.home.widgets.size()) {
            auto& w = st.home.widgets[idx];
            if (w.tasks.size() >= 20) { dlg.error = L"最多 20 项待办"; invalidate(); return; }
            w.tasks.push_back({ text, false }); saveSettingsNow();
        }
        closeDialog(); return;
    }
    if (dlg.kind == DLG_EVENT) {
        std::wstring title = trim(fld(0)), date = trim(fld(1));
        int y = 0, m = 0, d = 0;
        if (swscanf_s(date.c_str(), L"%d-%d-%d", &y, &m, &d) != 3 || y < 1900 || y > 2200 || m < 1 || m > 12 || d < 1 || d > 31) { dlg.error = L"日期格式应为 YYYY-MM-DD"; invalidate(); return; }
        if (title.empty()) title = L"倒数日"; if (title.size() > 80) title = title.substr(0, 80);
        int idx = dlg.arg;
        if (idx >= 0 && idx < (int)st.home.widgets.size()) { st.home.widgets[idx].eventTitle = title; st.home.widgets[idx].eventDate = fmt(L"%04d-%02d-%02d", y, m, d); saveSettingsNow(); }
        closeDialog(); return;
    }
}

void App::requestWeather(int idx) {
    if (idx < 0 || idx >= (int)st.home.widgets.size()) return;
    Widget& w = st.home.widgets[idx];
    if (!w.hasLoc || w.wBusy) return;
    w.wBusy = true; weatherWidget = idx; weatherBusy = true;
    double lat = w.lat, lon = w.lon;
    std::thread([lat, lon]() { app.weatherResult = fetchWeather(lat, lon); app.weatherBusy = false; PostMessageW(app.hwnd, WM_APP + 2, 0, 0); }).detach();
}
void App::onWeatherReady() {
    int idx = weatherWidget;
    if (idx >= 0 && idx < (int)st.home.widgets.size()) {
        Widget& w = st.home.widgets[idx]; w.wBusy = false;
        if (weatherResult.ok) { w.wOk = true; w.wDesc = weatherResult.desc; w.wTemp = weatherResult.temp; w.wFeel = weatherResult.feel; w.wHum = weatherResult.hum; w.wWind = weatherResult.wind; w.wStamp = nowMs(); w.wErr.clear(); }
        else { w.wErr = weatherResult.err; }
    }
    invalidate();
}
void App::requestGeocode(int idx, const std::wstring& city) {
    if (idx < 0 || idx >= (int)st.home.widgets.size()) return;
    geoWidget = idx; geoBusy = true; toast(L"正在查找城市…");
    std::thread([city]() {
        double lat = 0, lon = 0; std::wstring n, r, c; bool ok = geocode(city, lat, lon, n, r, c);
        app.geoLat = lat; app.geoLon = lon; app.geoName = n; app.geoRegion = r; app.geoCountry = c; app.geoOk = ok; app.geoBusy = false;
        PostMessageW(app.hwnd, WM_APP + 3, 0, 0);
    }).detach();
}
void App::onGeoReady() {
    int idx = geoWidget;
    if (geoOk && idx >= 0 && idx < (int)st.home.widgets.size()) {
        Widget& w = st.home.widgets[idx]; w.hasLoc = true; w.lat = geoLat; w.lon = geoLon; w.locName = geoName; w.locRegion = geoRegion; w.locCountry = geoCountry;
        w.wOk = false; w.wErr.clear(); saveSettingsNow(); requestWeather(idx);
    } else toast(L"未找到该城市，请换个名称重试");
    invalidate();
}

void App::runShortcut(int idx) {
    if (idx < 0 || idx >= (int)shortcuts.size()) return;
    auto& s = shortcuts[idx];
    // No first-run authorization: a shortcut runs immediately on every click.
    for (auto& stp : s.steps) if (stp.kind == L"Open") runShortcutTarget(stp.target, stp.args, stp.wd);
    toast(L"已运行：" + s.name);
}

void App::showSearchBox(bool show) {
    if (show) {
        if (!searchEdit) {
            searchEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)ID_SEARCH, inst, nullptr);
            SendMessageW(searchEdit, WM_SETFONT, (WPARAM)editFont(), TRUE);
        }
        RECT r{ (LONG)((W - 24 - 280) * dpi), (LONG)((52 + 14) * dpi), (LONG)((W - 24 - 16) * dpi), (LONG)((52 + 14 + 36) * dpi) };
        SetWindowPos(searchEdit, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_SHOWWINDOW);
    } else if (searchEdit) ShowWindow(searchEdit, SW_HIDE);
}

// ---------- popup menus ----------
void App::openAddWidgetMenu(float sx, float sy) {
    if (st.home.widgets.size() >= 12) { toast(L"最多添加 12 个组件"); return; }
    HMENU m = CreatePopupMenu();
    for (int i = 0; i < KIND_COUNT; ++i) { std::wstring label = std::wstring(KIND_TITLE[i]) + L"  ·  " + (i == 0 ? L"查看日期与月份" : i == 1 ? L"随手记下想法" : i == 2 ? L"专注倒计时" : i == 3 ? L"记录经过时间" : i == 4 ? L"添加、勾选完成" : i == 5 ? L"加减计数" : i == 6 ? L"今日/本周/今年进度" : i == 7 ? L"正在播放的内容" : i == 8 ? L"输入城市查看天气" : i == 9 ? L"纪念日倒数" : i == 10 ? L"固定常用快捷方式" : i == 11 ? L"专注 + 休息循环" : i == 12 ? L"蓝牙设备电量" : i == 13 ? L"网速、Wi-Fi 与延迟" : i == 14 ? L"单独调节每个应用音量" : L"读取与调节屏幕亮度"); AppendMenuW(m, MF_STRING, 100 + i, label.c_str()); }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | MF_GRAYED, 0, fmt(L"已添加 %d / 12", (int)st.home.widgets.size()).c_str());
    int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, (int)sx, (int)sy, 0, hwnd, nullptr); DestroyMenu(m);
    if (r >= 100 && r < 100 + KIND_COUNT) addWidgetByKind(KINDS[r - 100]);
}
void App::openHomeCustomMenu(float sx, float sy) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (st.home.use24 ? MF_CHECKED : 0), 501, L"24 小时制");
    AppendMenuW(m, MF_STRING | (st.home.showSeconds ? MF_CHECKED : 0), 502, L"显示秒");
    AppendMenuW(m, MF_STRING | (st.home.showDate ? MF_CHECKED : 0), 503, L"显示日期");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (st.home.clockStyle == L"Digital" ? MF_CHECKED : 0), 504, L"时钟样式：简洁数字");
    AppendMenuW(m, MF_STRING | (st.home.clockStyle == L"Flip" ? MF_CHECKED : 0), 505, L"时钟样式：翻页时钟");
    AppendMenuW(m, MF_STRING | (st.home.clockStyle == L"Analog" ? MF_CHECKED : 0), 506, L"时钟样式：指针时钟");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    HMENU sz = CreatePopupMenu();
    const double sizes[] = { .75, 1, 1.25, 1.5, 2 };
    for (int i = 0; i < 5; ++i)
        AppendMenuW(sz, MF_STRING | (std::fabs(st.home.size - sizes[i]) < .01 ? MF_CHECKED : 0), 510 + i, fmt(L"%d%%", (int)(sizes[i] * 100)).c_str());
    AppendMenuW(m, MF_POPUP, (UINT_PTR)sz, L"时钟大小");
    HMENU pos = CreatePopupMenu();
    AppendMenuW(pos, MF_STRING | (st.home.x < .34 ? MF_CHECKED : 0), 520, L"水平：靠左");
    AppendMenuW(pos, MF_STRING | (st.home.x >= .34 && st.home.x <= .66 ? MF_CHECKED : 0), 521, L"水平：居中");
    AppendMenuW(pos, MF_STRING | (st.home.x > .66 ? MF_CHECKED : 0), 522, L"水平：靠右");
    AppendMenuW(pos, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(pos, MF_STRING | (st.home.y < .34 ? MF_CHECKED : 0), 530, L"垂直：靠上");
    AppendMenuW(pos, MF_STRING | (st.home.y >= .34 && st.home.y <= .66 ? MF_CHECKED : 0), 531, L"垂直：居中");
    AppendMenuW(pos, MF_STRING | (st.home.y > .66 ? MF_CHECKED : 0), 532, L"垂直：靠下");
    AppendMenuW(pos, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(pos, MF_STRING, 540, L"位置归中");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)pos, L"时钟位置");
    AppendMenuW(m, MF_STRING, 541, L"时钟颜色…");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    HMENU bg = CreatePopupMenu();
    AppendMenuW(bg, MF_STRING | (st.home.background == L"Static" ? MF_CHECKED : 0), 542, L"静态 · 跟随主题");
    AppendMenuW(bg, MF_STRING | (st.home.background == L"Image" ? MF_CHECKED : 0), 543, L"本机图片…");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)bg, L"首页背景");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 544, L"恢复首页默认");
    int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, (int)sx, (int)sy, 0, hwnd, nullptr); DestroyMenu(m);
    if (r >= 501 && r <= 544) {
        if (r == 501) st.home.use24 = !st.home.use24;
        else if (r == 502) st.home.showSeconds = !st.home.showSeconds;
        else if (r == 503) st.home.showDate = !st.home.showDate;
        else if (r == 504) st.home.clockStyle = L"Digital";
        else if (r == 505) st.home.clockStyle = L"Flip";
        else if (r == 506) st.home.clockStyle = L"Analog";
        else if (r >= 510 && r < 515) st.home.size = sizes[r - 510];
        else if (r == 520) st.home.x = 0;
        else if (r == 521) st.home.x = .5;
        else if (r == 522) st.home.x = 1;
        else if (r == 530) st.home.y = 0;
        else if (r == 531) st.home.y = .5;
        else if (r == 532) st.home.y = 1;
        else if (r == 540) { st.home.x = .5; st.home.y = .5; }
        else if (r == 541) { openDialog(DLG_CLOCKCOLOR, -1); return; }
        else if (r == 542) { st.home.background = L"Static"; st.home.mediaPath.clear(); }
        else if (r == 543) { st.home.background = L"Image"; openBackgroundPicker(); return; }
        else if (r == 544) { openDialog(DLG_CONFIRM, 6, L"恢复首页时钟与背景默认设置？组件布局与数据会保留。"); return; }
        saveSettingsNow(); invalidate();
    }
}
void App::openWidgetMenu(int idx, float sx, float sy) {
    if (idx < 0 || idx >= (int)st.home.widgets.size()) return;
    Widget& w = st.home.widgets[idx];
    HMENU m = CreatePopupMenu(); int base = 200 + idx * 10;
    if (w.kind == L"Note") AppendMenuW(m, MF_STRING, base + 2, L"编辑便签…");
    if (w.kind == L"Todo") AppendMenuW(m, MF_STRING, base + 3, L"添加待办…");
    if (w.kind == L"Weather") AppendMenuW(m, MF_STRING, base + 4, L"设置城市…");
    if (w.kind == L"EventCountdown") AppendMenuW(m, MF_STRING, base + 5, L"设置倒数日…");
    if (w.kind == L"Shortcuts") { AppendMenuW(m, MF_STRING, base + 6, L"添加网址…"); AppendMenuW(m, MF_STRING, base + 7, L"管理全部快捷方式"); }
    if (w.kind == L"Pomodoro") AppendMenuW(m, MF_STRING, base + 8, L"重置番茄钟");
    if (w.kind == L"Countdown") AppendMenuW(m, MF_STRING, base + 9, L"重置倒计时");
    std::wstring rm = L"移除" + std::wstring(KIND_TITLE[0]);
    for (int i = 0; i < KIND_COUNT; ++i) if (w.kind == KINDS[i]) rm = std::wstring(L"移除") + KIND_TITLE[i];
    AppendMenuW(m, MF_STRING, base + 1, rm.c_str());
    int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, (int)sx, (int)sy, 0, hwnd, nullptr); DestroyMenu(m);
    if (r == base + 1) openDialog(DLG_CONFIRM, 3, L"移除此组件？其中的数据及未保存编辑也会一并移除。");
    else if (r == base + 2) openDialog(DLG_NOTE, idx);
    else if (r == base + 3) openDialog(DLG_TODO, idx);
    else if (r == base + 4) openDialog(DLG_CITY, idx);
    else if (r == base + 5) openDialog(DLG_EVENT, idx);
    else if (r == base + 6) openDialog(DLG_WEBSITE, -2, L"日常");
    else if (r == base + 7) setPage(PG_SHORTCUTS);
    else if (r == base + 8) { w.running = false; w.tAccum = 0; w.pomoBreak = false; w.pomoDone = 0; invalidate(); }
    else if (r == base + 9) { w.running = false; w.tAccum = 0; invalidate(); }
    if (r == base + 1) { dlg.arg2 = std::to_wstring(idx); }
}
void App::openShortcutMenu(int idx, float sx, float sy) {
    if (idx < 0 || idx >= (int)shortcuts.size()) return;
    HMENU m = CreatePopupMenu(); int base = 300 + idx * 10;
    AppendMenuW(m, MF_STRING, base + 1, L"运行");
    AppendMenuW(m, MF_STRING, base + 3, L"编辑…");
    AppendMenuW(m, MF_STRING, base + 2, L"删除…");
    int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, (int)sx, (int)sy, 0, hwnd, nullptr); DestroyMenu(m);
    if (r == base + 1) runShortcut(idx);
    else if (r == base + 3) openDialog(DLG_SHORTCUT, idx);
    else if (r == base + 2) { openDialog(DLG_CONFIRM, 1, L"删除快捷方式「" + shortcuts[idx].name + L"」？"); dlg.arg2 = std::to_wstring(idx); }
}
void App::openTrayMenu(float sx, float sy) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 401, L"打开 Secondary");
    AppendMenuW(m, MF_STRING, 404, L"隐藏界面");
    auto dls = displayList();
    HMENU sub = CreatePopupMenu();
    std::wstring cur = st.displayId.empty() ? L"" : st.displayId;
    for (int i = 0; i < (int)dls.size(); ++i) {
        bool checked = (cur == dls[i].id || (cur.empty() && dls[i].primary));
        std::wstring label = fmt(L"屏幕 %d：%s%s", i + 1, dls[i].name.c_str(), dls[i].primary ? L"（主屏）" : L"");
        AppendMenuW(sub, MF_STRING | (checked ? MF_CHECKED : 0), 500 + i, label.c_str());
    }
    AppendMenuW(m, MF_POPUP, (UINT_PTR)sub, L"选择显示器（全屏）");
    AppendMenuW(m, MF_STRING | (fullscreen ? 0 : MF_CHECKED), 405, L"窗口模式");
    AppendMenuW(m, MF_STRING | (startupEnabled() ? MF_CHECKED : 0), 402, L"开机启动");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 403, L"退出 Secondary");
    SetForegroundWindow(hwnd);
    int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, (int)sx, (int)sy, 0, hwnd, nullptr);
    DestroyMenu(m); // also destroys the submenu
    if (r == 401) { ShowWindow(hwnd, SW_SHOW); SetForegroundWindow(hwnd); invalidate(); }
    else if (r == 404) { ShowWindow(hwnd, SW_HIDE); SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); }
    else if (r >= 500 && r < 500 + (int)dls.size()) onClick(L"set:display:" + dls[r - 500].id);
    else if (r == 405) { st.displayId.clear(); saveSettingsNow(); returnToWindow(); toast(L"已返回一般窗口"); }
    else if (r == 402) setStartup(!startupEnabled());
    else if (r == 403) { exiting = true; PostMessageW(hwnd, WM_CLOSE, 0, 0); }
}

void App::onCommand(int id) {
    if (id == 401) { ShowWindow(hwnd, SW_SHOW); SetForegroundWindow(hwnd); return; }
    if (id == 402) { setStartup(!startupEnabled()); return; }
    if (id == 403) { exiting = true; PostMessageW(hwnd, WM_CLOSE, 0, 0); return; }
    if (id >= 100 && id < 100 + KIND_COUNT) { addWidgetByKind(KINDS[id - 100]); return; }
    if (id >= 200 && id < 300) {
        int idx = (id - 200) / 10, act = (id - 200) % 10;
        if (act == 1) { openDialog(DLG_CONFIRM, 3, L"移除此组件？其中的数据及未保存编辑也会一并移除。"); dlg.arg2 = std::to_wstring(idx); }
        else if (act == 2) openDialog(DLG_NOTE, idx); else if (act == 3) openDialog(DLG_TODO, idx);
        else if (act == 4) openDialog(DLG_CITY, idx); else if (act == 5) openDialog(DLG_EVENT, idx);
        else if (act == 6) openDialog(DLG_WEBSITE, -2, L"日常"); else if (act == 7) setPage(PG_SHORTCUTS);
        return;
    }
    if (id >= 300 && id < 400) {
        int idx = (id - 300) / 10, act = (id - 300) % 10;
        if (act == 1) runShortcut(idx);
        else if (act == 2) { openDialog(DLG_CONFIRM, 1, L"删除快捷方式「" + (idx < (int)shortcuts.size() ? shortcuts[idx].name : L"") + L"」？"); dlg.arg2 = std::to_wstring(idx); }
        return;
    }
}

bool App::button(P& p, const Rect& r, const std::wstring& label, const std::wstring& cmd, int style, float fontSize) {
    bool hov = hovered(cmd) && !cmd.empty(), down = pressed(cmd) && !cmd.empty();
    Gdiplus::ARGB fill = 0, border = 0, fg = th.text; float bw = 1;
    if (style == 1) {
        fill = dark ? 0xFFA8C6E1 : 0xFF7A6A55; fg = dark ? 0xFF111B29 : 0xFFFFFAF0;
        if (hov) fill = dark ? 0xFFBED6EC : 0xFF537896;
        if (down) fill = dark ? 0xFF93B5D4 : 0xFF3C586E;
    } else if (style == 2) {
        fill = hov ? th.hover : 0; if (down) fill = th.selected;
    } else if (style == 3) {
        fill = hov ? (dark ? 0xFF4A2A2A : 0xFFF7DDD9) : th.inset; fg = dark ? 0xFFFFB4AB : 0xFFB3261E; border = th.line;
    } else {
        fill = hov ? th.hover : th.inset; border = th.line; if (down) fill = th.selected;
    }
    if (fill) {
        p.round(r.x, r.y, r.w, r.h, 8, fill, border, bw);
        if (style == 1 && r.w > 24) p.line(r.x + 8, r.y + 1.f, r.x + r.w - 8, r.y + 1.f, dark ? 0x3FFFFFFF : 0x66FFF8E8, 1);
    }
    p.text(label, r.x + 6, r.y, r.w - 12, r.h, fontSize, fg, 1, false);
    if (!cmd.empty()) hot(r, cmd);
    return hov;
}

// ---------- input ----------
void App::mouseMove(float x, float y) {
    activeX = x; activeY = y;
    if (mouseDown) {
        if (dragShortcut >= 0) {
            if (std::fabs(x - dragShortcutX) + std::fabs(y - dragShortcutY) > 8) {
                const Hot* t = hit(x, y);
                if (t && t->cmd.rfind(L"sctile:", 0) == 0) {
                    int to = _wtoi(t->cmd.c_str() + 7);
                    if (to >= 0 && to < (int)shortcuts.size() && to != dragShortcut) {
                        Shortcut item = shortcuts[dragShortcut];
                        item.group = shortcuts[to].group;
                        shortcuts.erase(shortcuts.begin() + dragShortcut);
                        int ins = to > dragShortcut ? to - 1 : to;
                        shortcuts.insert(shortcuts.begin() + ins, item);
                        dragShortcut = ins; saveSettingsNow(); invalidate();
                    }
                }
            }
            return;
        }
        if (activeCmd.rfind(L"vol:", 0) == 0) {
            float t = (x - activeRect.x) / (activeRect.w > 1 ? activeRect.w : 1); t = std::clamp(t, 0.f, 1.f);
            if (activeCmd == L"vol:master") volSetMaster(t);
            else { unsigned long pid = (unsigned long)_wtoi(activeCmd.substr(activeCmd.rfind(L':') + 1).c_str()); volSetSessionVolume(pid, t); }
            vol = volRead(); lastVol = nowMs(); invalidate(); return;
        }
        if (dragWidget >= 0 && dragWidget < (int)st.home.widgets.size()) {
            auto& w = st.home.widgets[dragWidget];
            float dx = (x - canvas.x) - dragPxX, dy = (y - canvas.y) - dragPxY;
            Rect b = dragStartRect;
            if (dragMode == 1) {
                b.x = std::clamp(b.x + dx, 0.f, (std::max)(0.f, canvas.w - b.w));
                b.y = std::clamp(b.y + dy, 0.f, (std::max)(0.f, canvas.h - b.h));
            } else {
                b = resizeWidgetBounded(dragStartRect, dx, dy, dragEdges, canvas.w, canvas.h);
            }
            std::vector<Rect> peers;
            for (int i = 0; i < (int)st.home.widgets.size(); ++i) if (i != dragWidget) {
                float s; Rect r = widgetRect(i, s);
                peers.push_back({ r.x - canvas.x, r.y - canvas.y, r.w, r.h });
            }
            guideX = guideY = -1;
            if (!(GetKeyState(VK_MENU) & 0x8000))
                snapWidgetRect(b, dragMode == 1 ? 0 : dragEdges, dragMode == 1, peers, canvas.w, canvas.h, guideX, guideY);
            float travelX = canvas.w - b.w, travelY = canvas.h - b.h;
            w.x = travelX > 1 ? b.x / travelX : 0;
            w.y = travelY > 1 ? b.y / travelY : 0;
            if (dragMode == 2) {
                if (dragEdges & 5) { w.hasW = true; w.wscale = std::clamp((b.w - WPAD) / WNAT_W, 0.3f, 3.0f); }
                if (dragEdges & 10) { w.hasH = true; w.hscale = std::clamp((b.h - WPAD) / WNAT_H, 0.3f, 3.0f); }
            }
            invalidate(); return;
        }
        return;
    }
    const Hot* h = hit(x, y); std::wstring nc = h ? h->cmd : L"";
    if (nc != hoverCmd) { hoverCmd = nc; invalidate(); }
}
void App::mouseDownAt(float x, float y, int button) {
    activeX = x; activeY = y;
    const Hot* h = hit(x, y);
    if (button == 2) {
        // right click: widget / shortcut menus (hit returns the last registered hotspot)
        if (h) {
            const std::wstring& c = h->cmd;
            if (c.rfind(L"wframe:", 0) == 0 || c.rfind(L"wdrag:", 0) == 0) {
                int idx = _wtoi(c.c_str() + (c.rfind(L"wdrag:", 0) == 0 ? 6 : 7));
                POINT pt; GetCursorPos(&pt); openWidgetMenu(idx, (float)pt.x, (float)pt.y); return;
            }
            if (c.rfind(L"sctile:", 0) == 0 || c.rfind(L"sc:run:", 0) == 0) {
                int idx = _wtoi(c.c_str() + 7);
                POINT pt; GetCursorPos(&pt); openShortcutMenu(idx, (float)pt.x, (float)pt.y); return;
            }
        }
        return;
    }
    if (button != 1) return;
    if (dlg.kind != DLG_NONE) { activeCmd = h ? h->cmd : L""; mouseDown = true; return; }
    if (!h) {
        // header drag for moving the window
        if (y < 46) { ReleaseCapture(); SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0); return; }
        return;
    }
    mouseDown = true; activeCmd = h->cmd; activeRect = h->r; activeData = h->cmd;
    if (activeCmd.rfind(L"vol:", 0) == 0) {
        float t = (x - activeRect.x) / (activeRect.w > 1 ? activeRect.w : 1); t = std::clamp(t, 0.f, 1.f);
        if (activeCmd == L"vol:master") volSetMaster(t); else { unsigned long pid = (unsigned long)_wtoi(activeCmd.substr(activeCmd.rfind(L':') + 1).c_str()); volSetSessionVolume(pid, t); }
        vol = volRead(); lastVol = nowMs();
    } else if (activeCmd.rfind(L"wdrag:", 0) == 0) {
        int idx = _wtoi(activeCmd.c_str() + 6);
        if (idx >= 0 && idx < (int)st.home.widgets.size()) {
            dragWidget = idx; dragMode = 1; dragEdges = 0;
            float s; Rect f = widgetRect(idx, s);
            dragStartRect = { f.x - canvas.x, f.y - canvas.y, f.w, f.h };
            dragPxX = x - canvas.x; dragPxY = y - canvas.y;
            auto& ow = st.home.widgets[idx];
            origWX = ow.x; origWY = ow.y; origWS = ow.wscale; origHS = ow.hscale; origHasW = ow.hasW; origHasH = ow.hasH;
            selectedWidget = idx; guideX = guideY = -1;
        }
    } else if (activeCmd.rfind(L"w:", 0) == 0) {
        size_t p1 = activeCmd.find(':', 2);
        std::wstring sub = p1 == std::wstring::npos ? L"" : activeCmd.substr(p1 + 1);
        int idx = p1 == std::wstring::npos ? -1 : _wtoi(activeCmd.substr(2, p1 - 2).c_str());
        int edges = sub.rfind(L"resize:", 0) == 0 ? _wtoi(sub.c_str() + 7) : 0;
        if (idx >= 0 && idx < (int)st.home.widgets.size() && edges) {
            dragWidget = idx; dragMode = 2; dragEdges = edges;
            float s; Rect f = widgetRect(idx, s);
            dragStartRect = { f.x - canvas.x, f.y - canvas.y, f.w, f.h };
            dragPxX = x - canvas.x; dragPxY = y - canvas.y;
            auto& ow = st.home.widgets[idx];
            origWX = ow.x; origWY = ow.y; origWS = ow.wscale; origHS = ow.hscale; origHasW = ow.hasW; origHasH = ow.hasH;
            selectedWidget = idx; guideX = guideY = -1;
        }
    } else if (activeCmd.rfind(L"sc:run:", 0) == 0) {
        dragShortcut = _wtoi(activeCmd.c_str() + 7); dragShortcutX = x; dragShortcutY = y;
    }
    invalidate();
}
void App::mouseUpAt(float x, float y, int button) {
    activeX = x; activeY = y;
    if (button == 2) return;
    bool wasDown = mouseDown; std::wstring cmd = activeCmd;
    mouseDown = false; activeCmd.clear();
    if (dragShortcut >= 0) {
        int idx = dragShortcut; dragShortcut = -1;
        bool moved = std::fabs(x - dragShortcutX) + std::fabs(y - dragShortcutY) > 8;
        if (!moved && idx >= 0 && idx < (int)shortcuts.size()) runShortcut(idx);
        else if (moved) toast(L"已调整快捷方式顺序");
        invalidate(); return;
    }
    if (dragMode) { dragMode = 0; dragWidget = -1; dragEdges = 0; guideX = guideY = -1; saveSettingsNow(); invalidate(); return; }
    if (cmd.rfind(L"vol:", 0) == 0) { volDragging = false; invalidate(); return; }
    if (wasDown && !cmd.empty()) { const Hot* h = hit(x, y); if (h && h->cmd == cmd) onClick(cmd); }
    invalidate();
}
void App::mouseWheel(float delta) {
    if (page != PG_SHORTCUTS && page != PG_SETTINGS) return;
    scrollTarget = std::clamp(scrollTarget - delta * 64.f, 0.f, scrollMax);
    scroll = scrollTarget; invalidate();
}
void App::keyDown(WPARAM vk) {
    if (dlg.kind != DLG_NONE) { if (vk == VK_ESCAPE) dialogCancel(); return; }
    if (vk == VK_ESCAPE) {
        if (dragMode && dragWidget >= 0) {
            auto& w = st.home.widgets[dragWidget];
            w.x = origWX; w.y = origWY; w.wscale = origWS; w.hscale = origHS; w.hasW = origHasW; w.hasH = origHasH;
            dragMode = 0; dragWidget = -1; dragEdges = 0; guideX = guideY = -1;
            invalidate(); return;
        }
        if (fullscreen) { st.displayId.clear(); saveSettingsNow(); returnToWindow(); toast(L"已返回一般窗口"); return; }
        if (page == PG_GAME) setPage(PG_HOME);
        else if (page == PG_SETTINGS || page == PG_SHORTCUTS) setPage(PG_HOME);
    } else if (vk == VK_F5) { invalidate(); }
}

void App::onClick(const std::wstring& cmd) {
    if (dlg.kind != DLG_NONE) {
        if (cmd == L"dlg:ok") dialogAccept(); else if (cmd == L"dlg:cancel") dialogCancel();
        return;
    }
    if (cmd.rfind(L"nav:", 0) == 0) { setPage((PageId)_wtoi(cmd.c_str() + 4)); return; }
    if (cmd.rfind(L"win:", 0) == 0) {
        int i = _wtoi(cmd.c_str() + 4);
        if (i == 0) ShowWindow(hwnd, SW_MINIMIZE);
        else if (i == 1) ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
        else if (i == 2) ShowWindow(hwnd, SW_HIDE);
        return;
    }
    if (cmd.rfind(L"w:", 0) == 0) {
        size_t p1 = cmd.find(':', 2); if (p1 == std::wstring::npos) return;
        int idx = _wtoi(cmd.substr(2, p1 - 2).c_str()); std::wstring sub = cmd.substr(p1 + 1);
        if (idx >= 0 && idx < (int)st.home.widgets.size()) widgetClick(st.home.widgets[idx], idx, sub, activeX, activeY);
        return;
    }
    if (cmd == L"home:add") { POINT pt; GetCursorPos(&pt); openAddWidgetMenu((float)pt.x, (float)pt.y); return; }
    if (cmd == L"home:custom") { POINT pt; GetCursorPos(&pt); openHomeCustomMenu((float)pt.x, (float)pt.y); return; }
    if (cmd == L"sc:addweb") { openDialog(DLG_WEBSITE, -1, L"日常"); return; }
    if (cmd == L"sc:add") { openDialog(DLG_SHORTCUT, -1, L"日常"); return; }
    if (cmd == L"sc:layout") { st.scLayoutHorizontal = !st.scLayoutHorizontal; saveSettingsNow(); invalidate(); return; }
    if (cmd == L"sc:export") { exportShortcuts(); return; }
    if (cmd == L"sc:import") { importShortcuts(); return; }
    if (cmd.rfind(L"sc:run:", 0) == 0) { runShortcut(_wtoi(cmd.c_str() + 7)); return; }
    if (cmd.rfind(L"sc:del:", 0) == 0) {
        int idx = _wtoi(cmd.c_str() + 7); if (idx < 0 || idx >= (int)shortcuts.size()) return;
        openDialog(DLG_CONFIRM, 1, L"删除快捷方式「" + shortcuts[idx].name + L"」？"); dlg.arg2 = std::to_wstring(idx); return;
    }
    if (cmd.rfind(L"set:theme:", 0) == 0) { st.theme = cmd.substr(10); applyTheme(); saveSettingsNow(); return; }
    if (cmd.rfind(L"set:navsize:", 0) == 0) { st.navSize = cmd.substr(12); saveSettingsNow(); relayout(); return; }
    if (cmd.rfind(L"set:navpos:", 0) == 0) { st.navPos = cmd.substr(11); saveSettingsNow(); relayout(); return; }
    if (cmd.rfind(L"set:display:", 0) == 0) {
        auto dls = displayList();
        if (const DisplayInfo* d = displayById(dls, cmd.substr(12))) applyDisplay(*d, true);
        return;
    }
    if (cmd == L"set:window") { st.displayId.clear(); saveSettingsNow(); returnToWindow(); toast(L"已返回一般窗口"); return; }
    if (cmd == L"set:startup") { setStartup(!startupEnabled()); toast(startupEnabled() ? L"已开启开机启动" : L"已关闭开机启动"); return; }
    if (cmd == L"set:weatherkey") { openDialog(DLG_WEATHERKEY, -1); return; }
    if (cmd == L"set:weatherclear") { st.weatherKey.clear(); sysWeatherConfigure(L""); saveSettingsNow(); toast(L"已清除和风天气 Key"); return; }
    if (cmd == L"set:opendata") { ShellExecuteW(nullptr, L"open", dataDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL); return; }
    if (cmd == L"set:exit") { openDialog(DLG_CONFIRM, 4, L"退出 Secondary？后台监测与热键将停止。"); return; }
}

void App::openBackgroundPicker() {
    wchar_t file[MAX_PATH * 2] = {};
    OPENFILENAMEW of{ sizeof(of) };
    of.hwndOwner = hwnd;
    of.lpstrFilter = L"图片文件\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp\0所有文件\0*.*\0";
    of.lpstrFile = file; of.nMaxFile = MAX_PATH * 2;
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&of)) {
        st.home.mediaPath = file; st.home.background = L"Image"; bgImage.reset(); bgImagePath.clear();
        saveSettingsNow(); invalidate(); toast(L"已设置首页背景图片");
    } else if (st.home.mediaPath.empty()) {
        st.home.background = L"Static"; saveSettingsNow(); invalidate();
    }
}
void App::exportShortcuts() {
    wchar_t file[MAX_PATH * 2] = {}; wcscpy_s(file, L"shortcuts.json");
    OPENFILENAMEW of{ sizeof(of) };
    of.hwndOwner = hwnd; of.lpstrFilter = L"JSON 文件\0*.json\0";
    of.lpstrFile = file; of.nMaxFile = MAX_PATH * 2;
    of.lpstrDefExt = L"json"; of.Flags = OFN_OVERWRITEPROMPT;
    if (GetSaveFileNameW(&of)) {
        if (saveShortcutsTo(file, shortcuts)) toast(L"已导出 " + std::to_wstring(shortcuts.size()) + L" 个快捷方式");
        else toast(L"导出失败");
    }
}
void App::importShortcuts() {
    wchar_t file[MAX_PATH * 2] = {};
    OPENFILENAMEW of{ sizeof(of) };
    of.hwndOwner = hwnd; of.lpstrFilter = L"JSON 文件\0*.json\0";
    of.lpstrFile = file; of.nMaxFile = MAX_PATH * 2;
    of.Flags = OFN_FILEMUSTEXIST;
    if (GetOpenFileNameW(&of)) {
        auto list = loadShortcutsFrom(file);
        if (list.empty()) { toast(L"导入失败：文件中没有有效的快捷方式"); return; }
        shortcuts = list; saveShortcutsNow(); invalidate();
        toast(L"已导入 " + std::to_wstring(shortcuts.size()) + L" 个快捷方式");
    }
}
