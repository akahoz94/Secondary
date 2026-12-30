// Monitor brightness reading/writing: DDC/CI (external monitors) with WMI fallback (internal panels).
#pragma once
#include "displays.h"
#include <string>

struct BrightnessInfo {
    bool ok = false;
    int pct = -1;
    int min = 0, max = 0;
    bool canSet = false;
    std::wstring monitor;
    std::wstring method;
};

BrightnessInfo brightnessRead(const DisplayInfo* target);
bool brightnessSet(int pct, const DisplayInfo* target);
