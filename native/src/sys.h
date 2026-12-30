// System capabilities: samplers, WASAPI mixer, weather, shell execution, startup entry.
#pragma once
#include <string>
#include <vector>

struct SysMetrics {
    double cpu = 0, gpu = -1, memPct = 0, memUsedGB = 0, memTotalGB = 0, netDown = 0, netUp = 0, ping = -1;
    double cpuTemp = -1, gpuTemp = -1, diskRead = 0, diskWrite = 0;
    bool hasCpu = false, hasGpu = false, hasNet = false, hasCpuTemp = false, hasGpuTemp = false, hasDisk = false;
};
struct VolSession { unsigned long pid = 0; std::wstring name, exe; float volume = 1; bool muted = false; };
struct VolInfo { float master = 1; bool muted = false; bool ok = false; std::vector<VolSession> sessions; };
struct WeatherData { bool ok = false; std::wstring desc; double temp = 0, feel = 0, hum = 0, wind = 0; std::wstring err; };

void sysInit();
void sysShutdown();
// ICMP latency probe: the worker only exists while a Network widget is visible.
void sysPingSetActive(bool on);
// Releases the GPU temperature library (nvml.dll) when leaving the performance page.
void sysReleaseTemps();
SysMetrics sysSample(bool withTemps = false);
VolInfo volRead();
bool volSetMaster(float v);
bool volSetMasterMute(bool m);
bool volSetSessionVolume(unsigned long pid, float v);
bool volToggleSessionMute(unsigned long pid);
void sysWeatherConfigure(const std::wstring& apiKey);
WeatherData fetchWeather(double lat, double lon);
bool geocode(const std::wstring& city, double& lat, double& lon, std::wstring& name, std::wstring& region, std::wstring& country);
void runShortcutTarget(const std::wstring& target, const std::wstring& args, const std::wstring& wd);
bool startupEnabled();
void setStartup(bool on);
