// Monitor brightness over DDC/CI (same physical-monitor VCP path used by PowerToys PowerDisplay).
// No WMI/com proxy stub: keeps the process lean; unsupported panels report clearly in the widget.
#include "brightness.h"
#include <windows.h>
#include <highlevelmonitorconfigurationapi.h>
#include <physicalmonitorenumerationapi.h>
#include <algorithm>
#include <cmath>

static bool ddcBrightness(HMONITOR hmon, bool set, int pct, int& outPct, int& outMin, int& outMax) {
    if (!hmon) return false;
    DWORD cnt = 0;
    if (!GetNumberOfPhysicalMonitorsFromHMONITOR(hmon, &cnt) || cnt == 0 || cnt > 8) return false;
    PHYSICAL_MONITOR arr[8]{};
    if (!GetPhysicalMonitorsFromHMONITOR(hmon, cnt, arr)) return false;
    bool ok = false;
    for (DWORD i = 0; i < cnt; ++i) {
        HANDLE h = arr[i].hPhysicalMonitor;
        DWORD caps = 0, ct = 0, mn = 0, mx = 0, cur = 0;
        if (!GetMonitorCapabilities(h, &caps, &ct) || !(caps & MC_CAPS_BRIGHTNESS)) continue;
        if (!GetMonitorBrightness(h, &mn, &cur, &mx) || mx <= mn) continue;
        if (set) {
            DWORD v = mn + (DWORD)std::lround((mx - mn) * std::clamp(pct, 0, 100) / 100.0);
            if (SetMonitorBrightness(h, v)) { outPct = pct; ok = true; }
        } else {
            outPct = (int)std::lround((cur - mn) * 100.0 / (mx - mn));
            outMin = (int)mn; outMax = (int)mx; ok = true;
        }
        break;
    }
    DestroyPhysicalMonitors(cnt, arr);
    return ok;
}

BrightnessInfo brightnessRead(const DisplayInfo* target) {
    BrightnessInfo r;
    if (target) r.monitor = target->name;
    else {
        auto list = displayList();
        for (auto& d : list) if (d.primary) { r.monitor = d.name; target = &d; break; }
        if (!target && !list.empty()) { r.monitor = list[0].name; target = &list[0]; }
    }
    if (r.monitor.empty()) r.monitor = L"当前显示器";
    int pct = -1, mn = 0, mx = 0;
    if (target && ddcBrightness(target->handle, false, 0, pct, mn, mx)) {
        r.ok = true; r.pct = pct; r.min = mn; r.max = mx; r.canSet = true; r.method = L"DDC/CI";
    }
    return r;
}

bool brightnessSet(int pct, const DisplayInfo* target) {
    pct = std::clamp(pct, 0, 100);
    if (!target) {
        auto list = displayList();
        for (auto& d : list) if (d.primary) { target = &d; break; }
        if (!target && !list.empty()) target = &list[0];
    }
    int out = 0, mn = 0, mx = 0;
    return target && ddcBrightness(target->handle, true, pct, out, mn, mx);
}
