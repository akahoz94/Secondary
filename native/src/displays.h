// Multi-monitor enumeration compatible with the WPF version's DisplayId format.
#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct DisplayInfo {
    std::wstring id;       // DISPLAY_DEVICE.DeviceId (same format as WPF DisplayId)
    std::wstring name;     // friendly monitor name (DeviceString)
    std::wstring device;   // \\.\DISPLAY1
    RECT monitor{};        // physical pixels
    RECT work{};           // physical pixels
    HMONITOR handle = nullptr;
    bool primary = false;
    UINT dpi = 96;
    int w = 0, h = 0;      // monitor size in physical pixels
};

std::vector<DisplayInfo> displayList();
const DisplayInfo* displayById(const std::vector<DisplayInfo>& list, const std::wstring& id);
const DisplayInfo* displayForWindow(const std::vector<DisplayInfo>& list, HWND hwnd);
