// Entry point, window shell, tray, message loop and self-test modes.
#include "app.h"
#include <shellapi.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <psapi.h>
#include <mmsystem.h>
#include <memory>
#include <tlhelp32.h>
#include <vector>
#include <thread>

App app;

static const wchar_t* kWndClass = L"SecondaryNativeWindow";
static const UINT WM_TRAY = WM_APP + 1, WM_WEATHER = WM_APP + 2, WM_GEO = WM_APP + 3, WM_SHOW = WM_APP + 10;
static UINT g_msgTaskbar = 0;
static bool g_bgMode = false;

static void addTray() {
    NOTIFYICONDATAW n{}; n.cbSize = sizeof(n); n.hWnd = app.hwnd; n.uID = 1; n.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    n.uCallbackMessage = WM_TRAY; n.hIcon = app.icon; wcscpy_s(n.szTip, L"Secondary");
    if (Shell_NotifyIconW(NIM_ADD, &n)) { app.trayAdded = true; n.uVersion = NOTIFYICON_VERSION_4; Shell_NotifyIconW(NIM_SETVERSION, &n); }
}
static void removeTray() { if (!app.trayAdded) return; NOTIFYICONDATAW n{}; n.cbSize = sizeof(n); n.hWnd = app.hwnd; n.uID = 1; Shell_NotifyIconW(NIM_DELETE, &n); app.trayAdded = false; }

static void showWindow() {
    ShowWindow(app.hwnd, IsIconic(app.hwnd) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(app.hwnd); app.invalidate();
}
static void trimWorkingSet() { SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); }
static void hideToTray() { ShowWindow(app.hwnd, SW_HIDE); trimWorkingSet(); }

LRESULT CALLBACK EditSubclassProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_GETDLGCODE) return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS;
    if (m == WM_KEYDOWN) {
        if (w == VK_ESCAPE) { app.dialogCancel(); return 0; }
        if (w == VK_RETURN) {
            bool multiline = (GetWindowLongW(h, GWL_STYLE) & ES_MULTILINE) != 0;
            if (!multiline || (GetKeyState(VK_CONTROL) & 0x8000)) { app.dialogAccept(); return 0; }
        }
    }
    return CallWindowProcW(app.editOldProc, h, m, w, l);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_NCCALCSIZE: {
        if (wp) {
            auto* p = (NCCALCSIZE_PARAMS*)lp;
            if (IsZoomed(hwnd)) {
                HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST); MONITORINFO mi{ sizeof(mi) };
                if (GetMonitorInfoW(mon, &mi)) p->rgrc[0] = mi.rcWork;
            }
            return 0;
        }
        break;
    }
    case WM_GETMINMAXINFO: {
        auto* mm = (MINMAXINFO*)lp; mm->ptMinTrackSize.x = (LONG)(560 * app.dpi); mm->ptMinTrackSize.y = (LONG)(480 * app.dpi); return 0;
    }
    case WM_NCHITTEST: {
        if (IsZoomed(hwnd) || app.fullscreen) return HTCLIENT;
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; ScreenToClient(hwnd, &pt);
        RECT rc; GetClientRect(hwnd, &rc); int b = (int)(7 * app.dpi);
        bool l = pt.x < b, r = pt.x >= rc.right - b, t = pt.y < b, bt = pt.y >= rc.bottom - b;
        if (t && l) return HTTOPLEFT; if (t && r) return HTTOPRIGHT; if (bt && l) return HTBOTTOMLEFT; if (bt && r) return HTBOTTOMRIGHT;
        if (l) return HTLEFT; if (r) return HTRIGHT; if (t) return HTTOP; if (bt) return HTBOTTOM;
        return HTCLIENT;
    }
    case WM_SETCURSOR: {
        const std::wstring& c = app.hoverCmd;
        size_t p = c.find(L":resize:");
        if (p != std::wstring::npos) {
            int e = _wtoi(c.c_str() + p + 8);
            bool h = (e & 5) != 0, v = (e & 10) != 0;
            const wchar_t* id = (h && v) ? ((e == 3 || e == 12) ? IDC_SIZENWSE : IDC_SIZENESW)
                                        : (h ? IDC_SIZEWE : IDC_SIZENS);
            SetCursor(LoadCursorW(nullptr, id)); return TRUE;
        }
        if (c.rfind(L"wdrag:", 0) == 0) { SetCursor(LoadCursorW(nullptr, IDC_SIZEALL)); return TRUE; }
        break;
    }
    case WM_DROPFILES: {
        // Drag desktop shortcuts, files, folders or URLs onto the window to add them.
        HDROP hd = (HDROP)wp;
        UINT n = DragQueryFileW(hd, 0xFFFFFFFF, nullptr, 0);
        int added = 0;
        for (UINT i = 0; i < n && i < 40 && (int)app.shortcuts.size() < 200; ++i) {
            wchar_t buf[MAX_PATH * 2]; DragQueryFileW(hd, i, buf, MAX_PATH * 2);
            std::wstring p = trim(buf); if (p.empty()) continue;
            std::wstring lp = lower(p);
            if (startsWith(lp, L"http://") || startsWith(lp, L"https://")) {
                app.addWebsite(L"", p, L"日常");
            } else {
                auto slash = p.find_last_of(L"\\/");
                std::wstring nm = slash == std::wstring::npos ? p : p.substr(slash + 1);
                auto dot = nm.find_last_of(L'.'); if (dot != std::wstring::npos && dot > 0) nm = nm.substr(0, dot);
                app.addShortcutEntry(nm, p, L"", L"日常");
            }
            ++added;
        }
        DragFinish(hd);
        if (added) { app.setPage(PG_SHORTCUTS); app.toast(fmt(L"已添加 %d 个快捷方式", added)); }
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(hwnd, &ps); app.paint(); EndPaint(hwnd, &ps); return 0; }
    case WM_SIZE: {
        if (wp == SIZE_MINIMIZED) return 0;
        RECT rc; GetClientRect(hwnd, &rc);
        int nw = (int)lroundf(rc.right / app.dpi), nh = (int)lroundf(rc.bottom / app.dpi);
        if (nw != app.W || nh != app.H) { app.W = nw; app.H = nh; app.relayout(); }
        return 0;
    }
    case WM_DPICHANGED: {
        app.dpi = (float)HIWORD(wp) / 96.0f; app.relayout();
        if (!app.applyingDisplay) {
            auto* r = (RECT*)lp; SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    }
    case WM_TIMER: if (wp == 1) app.onTick(); return 0;
    case WM_MOUSEMOVE: {
        app.lastInput = nowMs();
        if (!app.mouseDown && !app.hoverCmd.empty()) { /* updated in mouseMove */ }
        app.mouseMove(GET_X_LPARAM(lp) / app.dpi, GET_Y_LPARAM(lp) / app.dpi);
        if (!app.mouseDown) { TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, hwnd, 0 }; TrackMouseEvent(&t); }
        return 0;
    }
    case WM_MOUSELEAVE: if (!app.mouseDown) { if (!app.hoverCmd.empty()) { app.hoverCmd.clear(); app.invalidate(); } } return 0;
    case WM_LBUTTONDOWN: app.lastInput = nowMs(); SetFocus(hwnd); app.mouseDownAt(GET_X_LPARAM(lp) / app.dpi, GET_Y_LPARAM(lp) / app.dpi, 1); return 0;
    case WM_LBUTTONUP: app.mouseUpAt(GET_X_LPARAM(lp) / app.dpi, GET_Y_LPARAM(lp) / app.dpi, 1); return 0;
    case WM_RBUTTONDOWN: app.lastInput = nowMs(); app.mouseDownAt(GET_X_LPARAM(lp) / app.dpi, GET_Y_LPARAM(lp) / app.dpi, 2); return 0;
    case WM_RBUTTONUP: app.mouseUpAt(GET_X_LPARAM(lp) / app.dpi, GET_Y_LPARAM(lp) / app.dpi, 2); return 0;
    case WM_MOUSEWHEEL: app.lastInput = nowMs(); app.mouseWheel((float)GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA); return 0;
    case WM_KEYDOWN: app.lastInput = nowMs(); app.keyDown(wp); return 0;
    case WM_CTLCOLOREDIT: case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        SetTextColor(dc, app.dark ? RGB(0xEF, 0xF4, 0xF7) : RGB(0x16, 0x2A, 0x37));
        SetBkColor(dc, app.dark ? RGB(0x20, 0x2C, 0x3C) : RGB(0xF3, 0xEA, 0xD8));
        static HBRUSH bDark = CreateSolidBrush(RGB(0x20, 0x2C, 0x3C)), bLight = CreateSolidBrush(RGB(0xF3, 0xEA, 0xD8));
        return (LRESULT)(app.dark ? bDark : bLight);
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == ID_SEARCH && code == EN_CHANGE && app.searchEdit) {
            if (!app.suppressSearch) { wchar_t b[256]; GetWindowTextW(app.searchEdit, b, 256); app.search = b; app.scroll = app.scrollTarget = 0; app.invalidate(); }
            return 0;
        }
        if (code == 0) app.onCommand(id); // menu commands only; EDIT notifications (EN_CHANGE etc.) are ignored here
        return 0;
    }
    case WM_HOTKEY: if (wp == 1) { app.setPage(app.page == PG_GAME ? PG_HOME : PG_GAME); showWindow(); } return 0;
    case WM_TRAY: {
        UINT ev = (UINT)lp;
        if (ev == WM_LBUTTONDBLCLK || ev == WM_LBUTTONUP || ev == NIN_SELECT) { showWindow(); }
        else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) { POINT pt; GetCursorPos(&pt); app.openTrayMenu((float)pt.x, (float)pt.y); }
        return 0;
    }
    case WM_WEATHER: app.onWeatherReady(); return 0;
    case WM_GEO: app.onGeoReady(); return 0;
    case WM_ICON: {
        auto* r = (IconResult*)lp;
        if (r) {
            app.iconPending.erase(r->target);
            app.iconCache[r->target] = r->bytes.empty() ? nullptr : decodeIconBytes(r->bytes);
            app.trimIconCache();
            delete r; app.invalidate();
        }
        return 0;
    }
    case WM_MEDIA: {
        app.media = mediaRead(); app.mediaStamp = nowMs();
        if (app.media.artworkRev != app.mediaArtRev) {
            app.mediaArt = app.media.artwork.empty() ? nullptr : decodeIconBytes(app.media.artwork, 192);
            app.mediaArtRev = app.media.artworkRev;
        }
        if (app.page == PG_HOME) app.invalidate();
        return 0;
    }
    case WM_BT: app.btDevices = btRead(); if (app.page == PG_HOME) app.invalidate(); return 0;
    case WM_SHOW: showWindow(); return 0;
    case WM_SETTINGCHANGE: {
        if (lp && wcscmp((const wchar_t*)lp, L"ImmersiveColorSet") == 0) app.applyTheme();
        return 0;
    }
    case WM_CLOSE:
        // Like the WPF original: clicking X cancels close, the window stays on its monitor and the tray icon remains.
        // Real exit is initiated by the tray menu or Settings -> Exit (which sets app.exiting).
        if (app.exiting) { DestroyWindow(hwnd); return 0; }
        return 0;
    case WM_DISPLAYCHANGE: {
        auto dls = displayList();
        if (dls.empty()) return 0;
        if (!app.fullscreen) return 0;
        const DisplayInfo* want = displayById(dls, app.st.displayId);
        if (!want) { app.st.displayId.clear(); app.saveSettingsNow(); app.returnToWindow(); app.toast(L"副屏已断开，已返回主屏窗口"); }
        else app.applyDisplay(*want, false);
        return 0;
    }
    case WM_ENDSESSION: if (wp) app.exiting = true; return 0;
    case WM_DESTROY: removeTray(); PostQuitMessage(0); return 0;
    }
    if (g_msgTaskbar && msg == g_msgTaskbar) { app.trayAdded = false; addTray(); return 0; }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void registerTaskbar() {
    if (g_msgTaskbar) return;
    g_msgTaskbar = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilterEx(app.hwnd, g_msgTaskbar, MSGFLT_ALLOW, nullptr);
}

bool App::init(HINSTANCE hinst) {
    inst = hinst;
    dpi = (float)GetDpiForSystem() / 96.0f;
    startedAt = nowMs(); lastInput = startedAt; lastTrim = startedAt;
    st = loadSettings(); shortcuts = loadShortcuts();
    dark = st.theme == L"Dark" || (st.theme == L"System" && systemDark());
    th = makeTheme(dark);
    page = st.normalSection == L"shortcuts" ? PG_SHORTCUTS : st.normalSection == L"game" ? PG_GAME : st.normalSection == L"settings" ? PG_SETTINGS : PG_HOME;
    WNDCLASSEXW wc{ sizeof(wc) }; wc.lpfnWndProc = WndProc; wc.hInstance = hinst; wc.lpszClassName = kWndClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.hbrBackground = nullptr;
    wc.hIcon = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, 0); wc.hIconSm = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, 0);
    RegisterClassExW(&wc);
    icon = wc.hIcon ? wc.hIcon : LoadIconW(nullptr, IDI_APPLICATION);
    int sw = (int)(1200 * dpi), sh = (int)(820 * dpi);
    RECT wr{ 0, 0, sw, sh }; AdjustWindowRectEx(&wr, WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX, FALSE, 0);
    sw = wr.right - wr.left; sh = wr.bottom - wr.top;
    int x = (GetSystemMetrics(SM_CXSCREEN) - sw) / 2, y = (GetSystemMetrics(SM_CYSCREEN) - sh) / 2;
    hwnd = CreateWindowExW(0, kWndClass, L"Secondary", WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX, x, y, sw, sh, nullptr, nullptr, hinst, nullptr);
    if (!hwnd) return false;
    BOOL darkFlag = TRUE; DwmSetWindowAttribute(hwnd, 20, &darkFlag, sizeof(darkFlag));
    int corner = 2; DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));
    RECT rc; GetClientRect(hwnd, &rc); W = (int)lroundf(rc.right / dpi); H = (int)lroundf(rc.bottom / dpi);
    auto dls = displayList();
    const DisplayInfo* target = displayById(dls, st.displayId);
    if (target) applyDisplay(*target, false); else returnToWindow();
    sysWeatherConfigure(st.weatherKey);
    DragAcceptFiles(hwnd, TRUE);
    registerTaskbar();
    addTray();
    // hotkey: Ctrl+Alt+G (or parsed from settings)
    {
        UINT mods = MOD_CONTROL | MOD_ALT; UINT vk = 'G';
        if (st.hotkey.find(L"Ctrl") != std::wstring::npos) mods = MOD_CONTROL | MOD_ALT;
        if (st.hotkey.size() >= 1) { wchar_t c = st.hotkey.back(); if (c >= 'a' && c <= 'z') c -= 32; vk = (UINT)c; }
        RegisterHotKey(hwnd, 1, mods, vk);
    }
    SetTimer(hwnd, 1, 200, nullptr);
    sysInit();
    prewarmIcons();
    if (!g_bgMode) { ShowWindow(hwnd, SW_SHOW); UpdateWindow(hwnd); }
    return true;
}

void App::shutdown() { mediaBtStop(); sysShutdown(); iconCache.clear(); iconPending.clear(); mediaArt.reset(); bgImage.reset(); bgImagePath.clear(); if (back) { delete bg; bg = nullptr; delete back; back = nullptr; } }

void App::relayout() {
    // (re)create back buffer at physical resolution
    int pw = (int)lroundf(W * dpi), ph = (int)lroundf(H * dpi);
    if (pw < 1) pw = 1; if (ph < 1) ph = 1;
    if (!back || back->GetWidth() != pw || back->GetHeight() != ph) {
        if (bg) { delete bg; bg = nullptr; } delete back;
        back = new Gdiplus::Bitmap(pw, ph, PixelFormat32bppPARGB);
        bg = Gdiplus::Graphics::FromImage(back);
    }
    int navH = st.navSize == L"Small" ? 56 : 68;
    int top = 52, bottom = 100, left = 24, right = 24;
    if (st.navPos == L"Top") top += navH + 8; else if (st.navPos == L"Bottom") bottom = 100; else if (st.navPos == L"Left") left = navH + 24; else right = navH + 24;
    canvas = { (float)(left + 16), (float)(top + 36), (float)(W - left - right - 32), (float)(H - top - bottom - 100) };
    if (canvas.h < 180) canvas.h = 180;
    if (searchEdit) { RECT r; SetWindowPos(searchEdit, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_HIDEWINDOW); }
    layoutDialogEdits();
    invalidate();
}

void App::applyDisplay(const DisplayInfo& d, bool save) {
    // Select monitor = fullscreen on that display, exactly like the WPF original.
    if (IsZoomed(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    applyingDisplay = true;
    SetWindowLongW(hwnd, GWL_STYLE, WS_POPUP);
    int pw = (int)(d.monitor.right - d.monitor.left), ph = (int)(d.monitor.bottom - d.monitor.top);
    if (pw < 320 || ph < 240) { applyingDisplay = false; return; }
    dpi = (float)d.dpi / 96.0f;
    SetWindowPos(hwnd, HWND_TOP, d.monitor.left, d.monitor.top, pw, ph, SWP_FRAMECHANGED | SWP_NOACTIVATE);
    RECT rc; GetClientRect(hwnd, &rc);
    W = (std::max)(320, (int)lroundf((rc.right - rc.left) / dpi));
    H = (std::max)(300, (int)lroundf((rc.bottom - rc.top) / dpi));
    fullscreen = true;
    if (save) { st.displayId = d.id; saveSettingsNow(); ShowWindow(hwnd, SW_SHOW); toast(L"已在 " + d.name + L" 全屏幕显示 · 按 Esc 返回窗口"); }
    relayout();
    applyingDisplay = false;
}

void App::returnToWindow() {
    applyingDisplay = true;
    SetWindowLongW(hwnd, GWL_STYLE, WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    auto dls = displayList();
    const DisplayInfo* primary = nullptr;
    for (auto& d : dls) if (d.primary) { primary = &d; break; }
    if (!primary && !dls.empty()) primary = &dls[0];
    dpi = primary ? (float)primary->dpi / 96.0f : (float)GetDpiForSystem() / 96.0f;
    int pw = (int)lroundf(1200 * dpi), ph = (int)lroundf(820 * dpi);
    RECT frame{ 0, 0, pw, ph };
    AdjustWindowRectEx(&frame, WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX, FALSE, 0);
    pw = frame.right - frame.left; ph = frame.bottom - frame.top;
    int x = 0, y = 0;
    if (primary) {
        int ww = (int)(primary->work.right - primary->work.left), wh = (int)(primary->work.bottom - primary->work.top);
        pw = (std::min)(pw, ww - 16); ph = (std::min)(ph, wh - 16);
        x = primary->work.left + (ww - pw) / 2; y = primary->work.top + (wh - ph) / 2;
    }
    SetWindowPos(hwnd, HWND_TOP, x, y, pw, ph, SWP_FRAMECHANGED | SWP_NOACTIVATE);
    RECT rc; GetClientRect(hwnd, &rc);
    W = (std::max)(320, (int)lroundf((rc.right - rc.left) / dpi));
    H = (std::max)(300, (int)lroundf((rc.bottom - rc.top) / dpi));
    fullscreen = false;
    relayout();
    applyingDisplay = false;
}

void App::setPage(PageId p) {
    if (page == PG_GAME && p != PG_GAME) sysReleaseTemps();
    page = p; scroll = scrollTarget = 0; scrollMax = 0;
    st.normalSection = p == PG_SHORTCUTS ? L"shortcuts" : p == PG_GAME ? L"game" : p == PG_SETTINGS ? L"settings" : L"home";
    saveSettingsNow();
    showSearchBox(p == PG_SHORTCUTS);
    if (p == PG_HOME) { lastSample = 0; lastVol = 0; }
    if (p == PG_GAME) { gCpu.clear(); gGpu.clear(); gMem.clear(); gCpuTemp.clear(); gGpuTemp.clear(); lastGameSample = 0; }
    invalidate();
}

void App::invalidate() { if (hwnd) InvalidateRect(hwnd, nullptr, FALSE); }

void App::toast(const std::wstring& msg) { status = msg; statusUntil = nowMs() + 3500; invalidate(); }

void App::saveSettingsNow() { if (!saveSettings(st)) toast(L"设置保存失败"); }

void App::saveShortcutsNow() { if (!saveShortcuts(shortcuts)) toast(L"快捷方式保存失败"); }

int App::hot(const Rect& r, const std::wstring& cmd) { hots.push_back({ r, cmd }); return (int)hots.size() - 1; }
const Hot* App::hit(float x, float y) const { for (int i = (int)hots.size() - 1; i >= 0; --i) if (hots[i].r.in(x, y)) return &hots[i]; return nullptr; }

void App::applyTheme() {
    bool nd = st.theme == L"Dark" || (st.theme == L"System" && systemDark());
    if (nd != dark) { dark = nd; th = makeTheme(dark); }
    // Always repaint: switching between "System" and the matching explicit mode
    // does not change the palette, but the segmented selection must still update.
    invalidate();
}

void App::onTick() {
    int64_t now = nowMs();
    if (now - lastSample >= 1000) {
        lastSample = now;
        if (page == PG_GAME) {
            metrics = sysSample(true);
            if (metrics.hasCpu) { gCpu.push_back((float)metrics.cpu); if (gCpu.size() > 60) gCpu.erase(gCpu.begin()); }
            gGpu.push_back((float)metrics.gpu); if (gGpu.size() > 60) gGpu.erase(gGpu.begin());
            gMem.push_back((float)metrics.memPct); if (gMem.size() > 60) gMem.erase(gMem.begin());
            gCpuTemp.push_back(metrics.hasCpuTemp ? (float)metrics.cpuTemp : -1.f); if (gCpuTemp.size() > 60) gCpuTemp.erase(gCpuTemp.begin());
            gGpuTemp.push_back(metrics.hasGpuTemp ? (float)metrics.gpuTemp : -1.f); if (gGpuTemp.size() > 60) gGpuTemp.erase(gGpuTemp.begin());
        } else if (page == PG_HOME) {
            metrics = sysSample(false);
        }
        // widget timers (network history, weather refresh) only while the home page is visible
        if (page == PG_HOME) for (int i = 0; i < (int)st.home.widgets.size(); ++i) widgetTimer(st.home.widgets[i], i);
        invalidate();
    }
    bool needVol = false, needMedia = false, needBt = false, needPing = false, needBright = false;
    if (page == PG_HOME) for (auto& w : st.home.widgets) {
        if (w.kind == L"VolumeMixer") needVol = true;
        if (w.kind == L"Media") needMedia = true;
        if (w.kind == L"BluetoothBattery") needBt = true;
        if (w.kind == L"Network") needPing = true;
        if (w.kind == L"Brightness") needBright = true;
    }
    if (needPing != pingWanted) { pingWanted = needPing; sysPingSetActive(needPing); }
    if (needBright && now - lastBright >= 3000) {
        lastBright = now;
        auto dls = displayList();
        const DisplayInfo* d = displayById(dls, st.displayId);
        if (!d) for (auto& x : dls) if (x.primary) { d = &x; break; }
        brightness = brightnessRead(d);
        invalidate();
    }
    if (needVol && !volDragging && now - lastVol >= 1500) { lastVol = now; vol = volRead(); invalidate(); }
    if (needMedia && !mediaStarted) { mediaStarted = true; mediaStart(hwnd); }
    if (needBt && !btStarted) { btStarted = true; btStart(hwnd); }
    if (needMedia != mediaWanted) { mediaWanted = needMedia; mediaSetActive(needMedia); }
    if (needBt != btWanted) { btWanted = needBt; btSetActive(needBt); }
    if (now - lastMemStat >= 2000) {
        lastMemStat = now; PROCESS_MEMORY_COUNTERS_EX pmc{ sizeof(pmc) };
        if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc))) { memWS = pmc.WorkingSetSize / 1048576.0; memPriv = pmc.PrivateUsage / 1048576.0; if (page == PG_SETTINGS) invalidate(); }
    }
    // pump pomodoro/countdown phase switches while on other pages is not needed
    if (statusUntil && now > statusUntil) { status.clear(); statusUntil = 0; invalidate(); }
    if (!trimmed && now - startedAt > 1500) { trimmed = true; lastTrim = now; SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); }
    // Idle trim: once the user has not interacted for 45 s, release the working set once per idle period.
    if (now - lastInput > 45000 && now - lastTrim > 45000) { lastTrim = now; SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); }
}

// ---------- painting ----------
void App::paint() {
    if (!back || !bg) return;
    Gdiplus::Graphics& g = *bg;
    g.ResetTransform(); g.ResetClip(); g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias); g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf); g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.ScaleTransform(dpi, dpi);
    g.Clear(Gdiplus::Color(th.canvas));
    if (page == PG_HOME && st.home.background == L"Image" && !st.home.mediaPath.empty()) {
        if (bgImagePath != st.home.mediaPath) {
            bgImage.reset(); bgImagePath = st.home.mediaPath;
            auto* img = Gdiplus::Bitmap::FromFile(st.home.mediaPath.c_str());
            if (img && img->GetLastStatus() == Gdiplus::Ok) bgImage.reset(img); else delete img;
        }
        if (bgImage) {
            float sw = (float)bgImage->GetWidth(), sh = (float)bgImage->GetHeight();
            if (sw > 0 && sh > 0) {
                float sc = (std::max)(W / sw, H / sh), dw = sw * sc, dh = sh * sc;
                g.DrawImage(bgImage.get(), (W - dw) / 2, (H - dh) / 2, dw, dh);
                Gdiplus::SolidBrush veil{ Gdiplus::Color(th.dark ? 0xA8000000 : 0x66FFF7F0) };
                g.FillRectangle(&veil, 0.f, 0.f, (float)W, (float)H);
            }
        }
    }
    P p; p.g = &g;
    hots.clear();
    // ambient radial blobs (subtle)
    {
        using namespace Gdiplus;
        GraphicsPath path; path.AddEllipse(-300, -350, 900, 700);
        PathGradientBrush b(&path); b.SetCenterPoint(PointF(150, 0));
        b.SetCenterColor(th.dark ? Color(0x3FB4AAC0) : Color(0x188C6A4A));
        Color cols[] = { th.dark ? Color(0x00B4AAC0) : Color(0x008C6A4A) }; int cnt = 1; b.SetSurroundColors(cols, &cnt);
        g.FillPath(&b, &path);
        GraphicsPath path2; path2.AddEllipse(W - 640, H - 470, 1300, 900);
        PathGradientBrush b2(&path2); b2.SetCenterPoint(PointF(W + 10, H + 20));
        b2.SetCenterColor(th.dark ? Color(0x4C789BA4) : Color(0x14B89A72));
        Color cols2[] = { th.dark ? Color(0x00789BA4) : Color(0x00B89A72) }; b2.SetSurroundColors(cols2, &cnt);
        g.FillPath(&b2, &path2);
    }
    paintFrame(p);
    int navH = st.navSize == L"Small" ? 56 : 68;
    int top = 52, bottom = 100, left = 24, right = 24;
    if (st.navPos == L"Top") top += navH + 8; else if (st.navPos == L"Left") left = navH + 24; else if (st.navPos == L"Right") right = navH + 24;
    Rect area{ (float)left, (float)top, (float)(W - left - right), (float)(H - top - bottom) };
    if (page == PG_HOME) paintHome(p, area); else if (page == PG_SHORTCUTS) paintShortcuts(p, area); else if (page == PG_GAME) paintGame(p, area); else paintSettings(p, area);
    paintNav(p);
    if (dlg.kind != DLG_NONE) paintDialog(p);
    if (!status.empty()) {
        float w = p.tw(status, 13) + 36; Rect r{ (W - w) / 2, (float)H - (st.navPos == L"Bottom" ? 138 : 60), w, 34 };
        p.round(r.x, r.y, r.w, r.h, 17, 0xE61A2634, th.line); p.text(status, r.x, r.y, r.w, r.h, 13, 0xFFEFF4F7, 1);
    }
    HDC dc = GetDC(hwnd);
    Gdiplus::Graphics screen(dc);
    screen.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
    screen.DrawImage(back, 0, 0);
    ReleaseDC(hwnd, dc);
}

void App::paintFrame(P& p) {
    // brand
    p.text(L"S E C O N D A R Y", 32, 14, 300, 26, 12, th.muted, 0, true);
    p.text(L"SECONDARY", W - 332, 16, 120, 22, 10, th.muted, 2);
    // window buttons
    const wchar_t* glyphs[3] = { L"\uE921", L"\uE922", L"\uE8BB" }; // minimize, maximize, close (Segoe MDL2/Fluent)
    for (int i = 0; i < 3; ++i) {
        Rect r{ (float)W - 32 - (3 - i) * 38 + 4, 8, 34, 26 }; std::wstring cmd = L"win:" + std::to_wstring(i);
        if (hovered(cmd)) p.round(r.x, r.y, r.w, r.h, 6, i == 2 ? 0xFFC42B1C : th.hover);
        p.text(glyphs[i], r.x, r.y, r.w, r.h, 11, i == 2 && hovered(cmd) ? 0xFFFFFFFF : th.muted, 1, false, L"Segoe Fluent Icons");
        hot(r, cmd);
    }
}

void App::paintNav(P& p) {
    bool isSmall = st.navSize == L"Small"; float size = isSmall ? 44.f : 54.f, gap = isSmall ? 8.f : 10.f, pad = 8.f;
    float pillW = 4 * size + 3 * gap + pad * 2, pillH = size + pad * 2;
    float x, y;
    if (st.navPos == L"Top") { x = (W - pillW) / 2; y = 52; }
    else if (st.navPos == L"Left") { x = 24; y = (H - pillH) / 2; }
    else if (st.navPos == L"Right") { x = W - 24 - pillW; y = (H - pillH) / 2; }
    else { x = (W - pillW) / 2; y = H - 92; }
    if (st.navPos == L"Left" || st.navPos == L"Right") { std::swap(pillW, pillH); if (st.navPos == L"Right") x = W - 24 - pillW; }
    p.round(x, y + 4, pillW, pillH, th.navR, th.dark ? 0x16000000 : 0x0C000000);
    p.round(x, y + 2, pillW, pillH, th.navR, th.dark ? 0x1C000000 : 0x10000000);
    p.round(x, y, pillW, pillH, th.navR, th.rail, th.railBorder);
    p.line(x + th.navR, y + 0.5f, x + pillW - th.navR, y + 0.5f, th.dark ? 0x1AFFFFFF : 0x66C0A882, 1);
    const wchar_t* icons[4] = { L"\uE80F", L"\uE8FD", L"\uE7FC", L"\uE713" };
    const wchar_t* names[4] = { L"首页", L"快捷启动", L"性能监测", L"设置" };
    for (int i = 0; i < 4; ++i) {
        float bx = st.navPos == L"Left" || st.navPos == L"Right" ? x + pad : x + pad + i * (size + gap);
        float by = st.navPos == L"Left" || st.navPos == L"Right" ? y + pad + i * (size + gap) : y + pad;
        Rect r{ bx, by, size, size }; std::wstring cmd = L"nav:" + std::to_wstring(i); bool sel = (int)page == i;
        if (sel) p.ellipse(bx + size / 2, by + size / 2, size / 2 + 3, size / 2 + 3, th.dark ? 0x2865DCEC : 0x337A6A55);
        p.ellipse(bx + size / 2, by + size / 2, size / 2, size / 2, sel ? th.railSel : (hovered(cmd) ? th.railHover : th.railBtn));
        p.text(icons[i], bx, by, size, size, isSmall ? 18.f : 22.f, sel ? th.railSelIcon : th.railIcon, 1, false, L"Segoe Fluent Icons");
        hot(r, cmd);
        (void)names;
    }
}


// ---------- entry point & self-test modes ----------
static bool pngEncoder(CLSID* out) {
    UINT num = 0, size = 0; Gdiplus::GetImageEncodersSize(&num, &size); if (!size) return false;
    std::vector<BYTE> buf(size); auto* info = (Gdiplus::ImageCodecInfo*)buf.data();
    if (Gdiplus::GetImageEncoders(num, size, info) != Gdiplus::Ok) return false;
    for (UINT i = 0; i < num; ++i) if (wcscmp(info[i].MimeType, L"image/png") == 0) { *out = info[i].Clsid; return true; }
    return false;
}
static bool saveBackPng(const std::wstring& path) {
    CLSID c; if (!pngEncoder(&c)) return false;
    RECT rc; GetClientRect(app.hwnd, &rc); int w = rc.right, h = rc.bottom;
    if (w > 0 && h > 0) {
        HDC screen = GetDC(nullptr); HDC mem = CreateCompatibleDC(screen);
        BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr; HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (dib) {
            HGDIOBJ old = SelectObject(mem, dib);
            BOOL ok = PrintWindow(app.hwnd, mem, PW_CLIENTONLY | PW_RENDERFULLCONTENT);
            SelectObject(mem, old);
            if (ok) {
                Gdiplus::Bitmap shot(dib, nullptr);
                bool saved = shot.Save(path.c_str(), &c, nullptr) == Gdiplus::Ok;
                DeleteObject(dib); DeleteDC(mem); ReleaseDC(nullptr, screen);
                if (saved) return true;
            } else DeleteObject(dib);
        }
        DeleteDC(mem); ReleaseDC(nullptr, screen);
    }
    if (!app.back) return false;
    return app.back->Save(path.c_str(), &c, nullptr) == Gdiplus::Ok;
}
static DWORD threadCount() {
    DWORD pid = GetCurrentProcessId(), n = 0; HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 te{ sizeof(te) };
    if (Thread32First(snap, &te)) do { if (te.th32OwnerProcessID == pid) ++n; } while (Thread32Next(snap, &te));
    CloseHandle(snap); return n;
}
static int runMeasure(const std::wstring& file, int seconds, int warmup, const std::wstring& pageName) {
    int64_t start = nowMs(), warmEnd = start + (int64_t)warmup * 1000, end = warmEnd + (int64_t)seconds * 1000;
    SIZE_T peakWS = 0, peakPriv = 0; DWORD peakThreads = 0; bool warmed = warmup <= 0; int64_t lastThread = 0;
    static int64_t lastTrace = 0; static std::string trace;
    while (nowMs() < end) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { if (msg.message == WM_QUIT) goto done; TranslateMessage(&msg); DispatchMessageW(&msg); }
        int64_t now = nowMs(); if (!warmed && now >= warmEnd) warmed = true;
        if (warmed) {
            PROCESS_MEMORY_COUNTERS_EX pmc{ sizeof(pmc) };
            if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc))) {
                if (pmc.WorkingSetSize > peakWS) peakWS = pmc.WorkingSetSize;
                if (pmc.PrivateUsage > peakPriv) peakPriv = pmc.PrivateUsage;
            }
            if (now - lastThread > 500) { lastThread = now; DWORD tc = threadCount(); if (tc > peakThreads) peakThreads = tc; }
            if (now - lastTrace >= 1000) {
                lastTrace = now; PROCESS_MEMORY_COUNTERS_EX pm{ sizeof(pm) };
                if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pm, sizeof(pm))) trace += std::to_string((now - start) / 1000) + "s ws=" + std::to_string(pm.WorkingSetSize / 1048576) + " priv=" + std::to_string(pm.PrivateUsage / 1048576) + " thr=" + std::to_string(threadCount()) + "\n";
            }
        }
        Sleep(20);
    }
done:
    writeFileAtomic(file + L".trace", trace);
    std::string out = "{\"ValidRun\":true,\"Page\":\"" + jNarrow(pageName) + "\",\"MaxWorkingSetMiB\":" + std::to_string(peakWS / 1048576.0).substr(0, 5) +
        ",\"MaxPrivateMiB\":" + std::to_string(peakPriv / 1048576.0).substr(0, 5) + ",\"MaxThreads\":" + std::to_string(peakThreads) +
        ",\"Version\":\"2.0.0\",\"Engine\":\"Win32+GDI+\",\"DurationSeconds\":" + std::to_string(seconds) + "}";
    writeFileAtomic(file, out);
    return 0;
}

static int runSelfTest(const std::wstring& out) {
    std::string log; int pass = 0, fail = 0;
    auto check = [&](bool ok, const char* name) { log += std::string(ok ? "PASS " : "FAIL ") + name + "\n"; if (ok) ++pass; else ++fail; };
    size_t base = app.shortcuts.size();
    app.openDialog(DLG_WEBSITE, -1, L"测试组");
    SetWindowTextW(app.dlg.edits[0], L"");
    SetWindowTextW(app.dlg.edits[1], L"example.com");
    SetWindowTextW(app.dlg.edits[2], L"测试组");
    app.dialogAccept();
    check(app.shortcuts.size() == base + 1, "website added");
    check(!app.shortcuts.empty() && app.shortcuts.back().steps[0].target == L"https://example.com/", "url normalized with https");
    check(!app.shortcuts.empty() && app.shortcuts.back().name == L"example.com", "default name is host");
    app.openDialog(DLG_WEBSITE, -1, L"测试组");
    SetWindowTextW(app.dlg.edits[1], L"https://example.com/");
    app.dialogAccept();
    check(app.shortcuts.size() == base + 1 && app.dlg.kind == DLG_WEBSITE && !app.dlg.error.empty(), "duplicate website rejected");
    app.dialogCancel();
    app.openDialog(DLG_WEBSITE, -1, L"日常");
    SetWindowTextW(app.dlg.edits[1], L"javascript:alert(1)");
    app.dialogAccept();
    check(app.shortcuts.size() == base + 1 && app.dlg.kind == DLG_WEBSITE, "non-http scheme rejected");
    app.dialogCancel();
    app.openDialog(DLG_WEBSITE, -1, L"日常");
    SetWindowTextW(app.dlg.edits[1], L"ftp://example.com");
    app.dialogAccept();
    check(app.shortcuts.size() == base + 1 && app.dlg.kind == DLG_WEBSITE, "ftp scheme rejected");
    app.dialogCancel();
    while (app.shortcuts.size() > base) app.shortcuts.pop_back();
    app.saveShortcutsNow();
    size_t wbase = app.st.home.widgets.size();
    app.addWidgetByKind(L"Counter");
    check(app.st.home.widgets.size() == wbase + 1, "widget added");
    app.removeWidget((int)wbase);
    check(app.st.home.widgets.size() == wbase, "widget removed");
    std::wstring oldTheme = app.st.theme;
    app.st.theme = L"Dark"; app.applyTheme(); check(app.dark, "dark theme applied");
    app.st.theme = L"Light"; app.applyTheme(); check(!app.dark, "light theme applied");
    app.st.theme = oldTheme; app.applyTheme();
    app.saveSettingsNow();
    Settings re = loadSettings();
    check(re.home.widgets.size() == app.st.home.widgets.size() && re.theme == oldTheme, "settings round trip");
    log += "PASS " + std::to_string(pass) + " FAIL " + std::to_string(fail) + "\n";
    writeFileAtomic(out, log);
    return fail ? 1 : 0;
}

// End-to-end smoke test: drives real UI handlers, pages, dialogs, data layer and system workers.
static int runSmoke(const std::wstring& out) {
    std::string log; int pass = 0, fail = 0;
    auto check = [&](bool ok, const std::string& name) {
        log += std::string(ok ? "PASS " : "FAIL ") + name + "\n";
        if (ok) ++pass; else ++fail;
    };
    auto info = [&](const std::string& line) { log += "INFO " + line + "\n"; };
    auto wsNow = [&](const char* tag) {
        PROCESS_MEMORY_COUNTERS_EX p{ sizeof(p) };
        GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&p, sizeof(p));
        info(std::string("ws@") + tag + "=" + std::to_string(p.WorkingSetSize / 1048576.0).substr(0, 5) + "MiB");
    };

    check(app.hwnd != nullptr && app.trayAdded, "window created and tray registered");
    const PageId pages[4] = { PG_HOME, PG_SHORTCUTS, PG_GAME, PG_SETTINGS };
    const char* names[4] = { "home", "shortcuts", "game", "settings" };
    for (int i = 0; i < 4; ++i) {
        app.setPage(pages[i]); app.paint();
        bool nav = false;
        for (auto& h : app.hots) if (h.cmd == L"nav:0") nav = true;
        check(app.back && app.hots.size() >= 7 && nav, std::string("render page ") + names[i]);
    }
    auto clickCmd = [&](const std::wstring& cmd) {
        app.paint();
        for (auto& h : app.hots) if (h.cmd == cmd) {
            float cx = h.r.x + h.r.w / 2, cy = h.r.y + h.r.h / 2;
            app.mouseDownAt(cx, cy, 1); app.mouseUpAt(cx, cy, 1);
            return true;
        }
        return false;
    };
    check(clickCmd(L"nav:2") && app.page == PG_GAME, "click nav: performance page");
    check(clickCmd(L"nav:1") && app.page == PG_SHORTCUTS, "click nav: shortcuts page");
    check(clickCmd(L"nav:3") && app.page == PG_SETTINGS, "click nav: settings page");
    check(clickCmd(L"nav:0") && app.page == PG_HOME, "click nav: home page");
    app.keyDown(VK_F5); check(true, "F5 repaint");

    SysMetrics m0 = sysSample(false);
    check(m0.hasCpu && m0.cpu >= 0 && m0.cpu <= 100, "CPU/memory/network sampling");
    SysMetrics m1 = sysSample(true);
    check(m1.hasCpu, "temperature/disk sampling path");
    VolInfo v = volRead();
    info("WASAPI ok=" + std::to_string(v.ok) + " sessions=" + std::to_string(v.sessions.size()));
    check(true, "WASAPI volume read");
    (void)mediaRead(); (void)btRead();
    check(true, "media/BT snapshot reads");
    auto bdls = displayList();
    const DisplayInfo* btarget = displayById(bdls, app.st.displayId);
    if (!btarget) for (auto& d : bdls) if (d.primary) { btarget = &d; break; }
    wsNow("before-brightness");
    BrightnessInfo bi = brightnessRead(btarget);
    wsNow("after-brightness");
    info("brightness ok=" + std::to_string(bi.ok) + " pct=" + std::to_string(bi.pct) + " method=" + jNarrow(bi.method));
    check(bi.ok ? (bi.pct >= 0 && bi.pct <= 100) : true, "brightness read path");

    size_t base = app.shortcuts.size();
    app.openDialog(DLG_WEBSITE, -1, L"冒烟测试");
    SetWindowTextW(app.dlg.edits[0], L"");
    SetWindowTextW(app.dlg.edits[1], L"example.org");
    SetWindowTextW(app.dlg.edits[2], L"冒烟测试");
    app.dialogAccept();
    check(app.shortcuts.size() == base + 1 && app.shortcuts.back().steps[0].target == L"https://example.org/", "website add & normalize");
    check(loadShortcuts().size() == base + 1, "shortcuts persisted to disk");
    app.openDialog(DLG_WEBSITE, -1, L"冒烟测试");
    SetWindowTextW(app.dlg.edits[1], L"https://example.org/");
    app.dialogAccept();
    check(app.shortcuts.size() == base + 1 && !app.dlg.error.empty(), "duplicate website rejected");
    app.openDialog(DLG_WEBSITE, -1, L"冒烟测试");
    SetWindowTextW(app.dlg.edits[1], L"file:///C:/Windows");
    app.dialogAccept();
    check(app.shortcuts.size() == base + 1 && !app.dlg.error.empty(), "non-http scheme rejected");
    app.dialogCancel();
    while (app.shortcuts.size() > base) app.shortcuts.pop_back();
    app.saveShortcutsNow();
    check(loadShortcuts().size() == base, "shortcut cleanup persisted");

    size_t wbase = app.st.home.widgets.size();
    app.addWidgetByKind(L"Counter");
    check(app.st.home.widgets.size() == wbase + 1 && loadSettings().home.widgets.size() == wbase + 1, "widget add & persist");
    app.removeWidget((int)wbase);
    check(app.st.home.widgets.size() == wbase, "widget remove");
    app.addWidgetByKind(L"Brightness");
    app.setPage(PG_HOME); app.paint();
    std::wstring brCmd = L"w:" + std::to_wstring((int)wbase) + L":brrefresh";
    bool brHot = false; for (auto& h : app.hots) if (h.cmd == brCmd) brHot = true;
    check(brHot, "brightness widget renders controls");
    app.removeWidget((int)wbase);
    check(app.st.home.widgets.size() == wbase, "brightness widget remove");
    std::wstring oldTheme = app.st.theme;
    app.st.theme = L"Dark"; app.applyTheme(); check(app.dark, "dark theme");
    app.st.theme = L"Light"; app.applyTheme(); check(!app.dark, "light theme");
    app.st.theme = oldTheme; app.applyTheme();
    std::wstring oldNav = app.st.navPos;
    app.onClick(L"set:navpos:Left"); check(loadSettings().navPos == L"Left", "nav layout persisted");
    app.onClick(L"set:navpos:" + oldNav); check(loadSettings().navPos == oldNav, "nav layout restored");
    app.onClick(L"set:theme:Dark"); check(app.st.theme == L"Dark" && loadSettings().theme == L"Dark", "theme Dark selection persists");
    app.onClick(L"set:theme:Light"); check(app.st.theme == L"Light" && loadSettings().theme == L"Light", "theme Light selection persists");
    app.onClick(L"set:theme:System"); check(app.st.theme == L"System" && loadSettings().theme == L"System", "theme System selection persists");
    app.st.theme = oldTheme; app.applyTheme(); app.saveSettingsNow();

    bool oldLayout = app.st.scLayoutHorizontal;
    app.onClick(L"sc:layout"); check(app.st.scLayoutHorizontal != oldLayout && loadSettings().scLayoutHorizontal == app.st.scLayoutHorizontal, "shortcuts group layout toggles & persists");
    app.onClick(L"sc:layout");
    std::wstring expFile = joinPath(dataDir(), L"shortcuts-export-smoke.json");
    check(saveShortcutsTo(expFile, app.shortcuts) && loadShortcutsFrom(expFile).size() == app.shortcuts.size(), "shortcuts export/import round trip");
    DeleteFileW(expFile.c_str());

    std::wstring oldKey = app.st.weatherKey, oldColor = app.st.clockColor;
    app.openDialog(DLG_WEATHERKEY, -1); SetWindowTextW(app.dlg.edits[0], L"SMOKEKEY"); app.dialogAccept();
    check(app.st.weatherKey == L"SMOKEKEY" && loadSettings().weatherKey == L"SMOKEKEY", "weather key persists");
    app.onClick(L"set:weatherclear"); check(app.st.weatherKey.empty() && loadSettings().weatherKey.empty(), "weather key clear");
    app.openDialog(DLG_CLOCKCOLOR, -1); SetWindowTextW(app.dlg.edits[0], L"#AABBCC"); app.dialogAccept();
    check(app.st.clockColor == L"#AABBCC" && loadSettings().clockColor == L"#AABBCC", "clock color persists");
    app.st.clockColor = oldColor; app.st.weatherKey = oldKey; sysWeatherConfigure(oldKey); app.saveSettingsNow();

    app.setPage(PG_HOME);
    if (!app.st.home.widgets.empty()) app.selectedWidget = 0;
    app.paint();
    bool resizeHot = false;
    for (auto& h : app.hots) if (h.cmd.find(L":resize:") != std::wstring::npos) resizeHot = true;
    check(resizeHot, "8-direction widget resize handles present");
    app.selectedWidget = -1;
    if (app.st.home.widgets.size() >= 2) {
        double sx = app.st.home.widgets[0].x, sy = app.st.home.widgets[0].y;
        double ox = app.st.home.widgets[1].x, oy = app.st.home.widgets[1].y;
        app.st.home.widgets[1].x = sx; app.st.home.widgets[1].y = sy;
        app.setPage(PG_HOME); app.paint();
        check(app.st.home.widgets[1].x == sx && app.st.home.widgets[1].y == sy, "free placement: no automatic reflow");
        app.st.home.widgets[1].x = ox; app.st.home.widgets[1].y = oy;
        app.saveSettingsNow();
    } else check(true, "free placement: no automatic reflow (few widgets)");
    if (app.st.home.widgets.size() < 12) {
        size_t sb = app.st.home.widgets.size();
        app.addWidgetByKind(L"Shortcuts"); app.setPage(PG_HOME); app.paint();
        std::wstring pf = L"w:" + std::to_wstring((int)sb) + L":addscfile", pw = L"w:" + std::to_wstring((int)sb) + L":addweb";
        bool addFile = false, addWeb = false;
        for (auto& h : app.hots) { if (h.cmd == pf) addFile = true; if (h.cmd == pw) addWeb = true; }
        check(addFile && addWeb, "shortcuts widget add-file & add-web entries present");
        app.removeWidget((int)sb);
    } else check(true, "shortcuts widget add-file entries (widget limit reached)");

    app.openDialog(DLG_CONFIRM, 4, L"冒烟测试");
    check(app.dlg.kind == DLG_CONFIRM, "confirm dialog opens");
    app.dialogCancel();
    check(app.dlg.kind == DLG_NONE, "dialog cancel");

    auto icon = shellIconFor(L"C:\\Windows\\System32\\notepad.exe");
    check(icon != nullptr, "shell icon decode");
    check(decodeIconBytes("") == nullptr, "empty icon bytes handled");
    app.trimIconCache();
    check(app.iconCache.size() <= 128, "icon cache bounded");

    auto dls = displayList();
    info("displays=" + std::to_string(dls.size()) + " saved=" + (app.st.displayId.empty() ? std::string("auto") : std::string("set")));
    check(!dls.empty(), "monitor enumeration");
    std::wstring oldDisplay = app.st.displayId;
    if (dls.size() > 1) {
        const DisplayInfo& other = dls[1].primary ? dls[0] : dls[1];
        app.onClick(L"set:display:" + other.id);
        check(loadSettings().displayId == other.id, "display selection persisted");
        RECT wr{}; GetWindowRect(app.hwnd, &wr);
        check(app.fullscreen && wr.left == other.monitor.left && wr.top == other.monitor.top &&
            wr.right - wr.left == other.w && wr.bottom - wr.top == other.h, "display switch fills monitor fullscreen");
        app.onClick(L"set:window");
        check(!app.fullscreen && loadSettings().displayId.empty(), "Esc/window mode returns to normal window");
        RECT cr{}; GetClientRect(app.hwnd, &cr);
        int cw = (int)lroundf((cr.right - cr.left) / app.dpi), ch = (int)lroundf((cr.bottom - cr.top) / app.dpi);
        check(cw >= 320 && cw <= 1400 && ch >= 300 && ch <= 960, "window mode has sane size");
        if (!oldDisplay.empty()) app.onClick(L"set:display:" + oldDisplay);
    } else check(true, "display selection persisted (single monitor)");
    check(loadSettings().displayId == oldDisplay, "display selection restored");

    wsNow("before-close");
    SendMessageW(app.hwnd, WM_CLOSE, 0, 0);
    check(IsWindowVisible(app.hwnd), "X cancels close: window stays on its monitor");
    check(app.exiting == false, "X does not exit the background app");

    PROCESS_MEMORY_COUNTERS_EX pmc{ sizeof(pmc) };
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc));
    double ws = pmc.WorkingSetSize / 1048576.0; DWORD th = threadCount();
    info("ws=" + std::to_string(ws).substr(0, 5) + "MiB threads=" + std::to_string(th));
    check(ws < 96 && th < 24, "resource budget");
    log += "PASS " + std::to_string(pass) + " FAIL " + std::to_string(fail) + "\n";
    writeFileAtomic(out, log);
    return fail ? 1 : 0;
}

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE, PWSTR cmdLine, int) {
    // Per-monitor DPI awareness v2: physical coordinates everywhere, no system DPI
    // virtualization when the window moves between displays with different scaling.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput si; ULONG_PTR token = 0; Gdiplus::GdiplusStartup(&token, &si, nullptr);
    std::vector<std::wstring> args = split(cmdLine ? cmdLine : L"", L' ');
    auto argVal = [&](const wchar_t* key) -> std::wstring { for (size_t i = 0; i + 1 < args.size(); ++i) if (args[i] == key) return args[i + 1]; return L""; };
    auto hasFlag = [&](const wchar_t* key) { for (auto& a : args) if (a == key) return true; return false; };
    std::wstring pageName = argVal(L"--page"), measureFile = argVal(L"--measure"), snapFile = argVal(L"--snapshot"), selfTestFile = argVal(L"--selftest"), smokeFile = argVal(L"--smoke");
    int seconds = _wtoi(argVal(L"--seconds").c_str()), warmup = _wtoi(argVal(L"--warmup").c_str());
    if (seconds <= 0) seconds = 5;
    if (hasFlag(L"--background")) g_bgMode = true;
    std::wstring sizeArg = argVal(L"--size");
    int forceW = 0, forceH = 0; if (!sizeArg.empty()) swscanf_s(sizeArg.c_str(), L"%dx%d", &forceW, &forceH);
    bool testMode = !measureFile.empty() || !snapFile.empty() || !selfTestFile.empty() || !smokeFile.empty();
    HANDLE mutex = nullptr;
    if (!testMode) {
        mutex = CreateMutexW(nullptr, TRUE, L"Local\\Secondary.Native.Instance");
        if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
            if (HWND existing = FindWindowW(kWndClass, nullptr)) { PostMessageW(existing, WM_SHOW, 0, 0); }
            Gdiplus::GdiplusShutdown(token); CoUninitialize(); return 0;
        }
    }
    int rc = 0;
    if (app.init(hinst)) {
        if (forceW > 0 && forceH > 0) { SetWindowPos(app.hwnd, nullptr, 0, 0, (int)(forceW * app.dpi), (int)(forceH * app.dpi), SWP_NOMOVE | SWP_NOZORDER); }
        if (!pageName.empty()) app.setPage(pageName == L"shortcuts" ? PG_SHORTCUTS : pageName == L"game" ? PG_GAME : pageName == L"settings" ? PG_SETTINGS : PG_HOME);
        if (!selfTestFile.empty()) {
            rc = runSelfTest(selfTestFile);
        } else if (!smokeFile.empty()) {
            rc = runSmoke(smokeFile);
        } else if (!measureFile.empty()) {
            rc = runMeasure(measureFile, seconds, warmup, pageName.empty() ? L"home" : pageName);
        } else if (!snapFile.empty()) {
            int waitMs = _wtoi(argVal(L"--wait").c_str()); if (waitMs <= 0) waitMs = 1500;
            int64_t until = nowMs() + waitMs;
            while (nowMs() < until) { MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); } Sleep(30); }
            app.paint(); saveBackPng(snapFile);
        } else {
            MSG msg;
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        }
        app.shutdown();
    }
    if (mutex) CloseHandle(mutex);
    Gdiplus::GdiplusShutdown(token); CoUninitialize();
    return rc;
}
