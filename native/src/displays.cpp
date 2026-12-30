#include "displays.h"
#include <algorithm>

static BOOL CALLBACK enumMonitors(HMONITOR hmon, HDC, LPRECT, LPARAM lp) {
    auto* list = (std::vector<DisplayInfo>*)lp;
    MONITORINFOEXW mi{}; mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hmon, (MONITORINFO*)&mi)) return TRUE;
    DisplayInfo d;
    d.device = mi.szDevice;
    d.handle = hmon;
    d.monitor = mi.rcMonitor;
    d.work = mi.rcWork;
    d.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    d.w = (int)(mi.rcMonitor.right - mi.rcMonitor.left);
    d.h = (int)(mi.rcMonitor.bottom - mi.rcMonitor.top);
    DISPLAY_DEVICEW dd{}; dd.cb = sizeof(dd);
    if (EnumDisplayDevicesW(mi.szDevice, 0, &dd, 1)) {
        if (dd.DeviceID[0]) d.id = dd.DeviceID;
        if (dd.DeviceString[0]) d.name = dd.DeviceString;
    }
    if (d.id.empty()) d.id = d.device;
    if (d.name.empty()) d.name = d.device;
    UINT dx = 96, dy = 96;
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (shcore) {
        typedef HRESULT(WINAPI* GetDpiForMonitor_t)(HMONITOR, int, UINT*, UINT*);
        auto fn = (GetDpiForMonitor_t)GetProcAddress(shcore, "GetDpiForMonitor");
        if (fn && SUCCEEDED(fn(hmon, 0 /*MDT_EFFECTIVE_DPI*/, &dx, &dy)) && dx > 0) d.dpi = dx;
        FreeLibrary(shcore);
    }
    list->push_back(d);
    return TRUE;
}

std::vector<DisplayInfo> displayList() {
    std::vector<DisplayInfo> list;
    EnumDisplayMonitors(nullptr, nullptr, enumMonitors, (LPARAM)&list);
    std::stable_sort(list.begin(), list.end(), [](const DisplayInfo& a, const DisplayInfo& b) {
        if (a.primary != b.primary) return a.primary;
        return a.device < b.device;
    });
    return list;
}
const DisplayInfo* displayById(const std::vector<DisplayInfo>& list, const std::wstring& id) {
    if (id.empty()) return nullptr;
    for (auto& d : list) if (d.id == id || d.device == id) return &d;
    return nullptr;
}
const DisplayInfo* displayForWindow(const std::vector<DisplayInfo>& list, HWND hwnd) {
    HMONITOR h = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (!h) return nullptr;
    MONITORINFOEXW mi{}; mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(h, (MONITORINFO*)&mi)) return nullptr;
    for (auto& d : list) if (d.device == mi.szDevice) return &d;
    return nullptr;
}
