#include "sys.h"
#include "model.h"
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <icmpapi.h>
#include <winhttp.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <audiopolicy.h>
#include <atomic>
#include <thread>
#include <chrono>

static std::atomic<double> g_ping{ -1 };
static std::atomic<bool> g_stop{ false };
static std::atomic<int> g_pingGen{ 0 };
static std::atomic<bool> g_pingOn{ false };

// Only runs while a Network widget is visible on the home page: no ICMP traffic or thread otherwise.
static void pingLoop(int gen) {
    HANDLE h = IcmpCreateFile(); if (h == INVALID_HANDLE_VALUE) return;
    IPAddr addr = 0x050505DF; // 223.5.5.5 in network byte order
    char req[32] = { 0 }; char rep[sizeof(ICMP_ECHO_REPLY) + 64];
    while (!g_stop && g_pingGen.load() == gen) {
        DWORD r = IcmpSendEcho(h, addr, req, sizeof(req), nullptr, rep, sizeof(rep), 1500);
        if (r > 0) { auto* e = (PICMP_ECHO_REPLY)rep; g_ping = e->Status == 0 ? (double)e->RoundTripTime : -1; } else g_ping = -1;
        for (int i = 0; i < 20 && !g_stop && g_pingGen.load() == gen; ++i) Sleep(100);
    }
    IcmpCloseHandle(h);
}
void sysPingSetActive(bool on) {
    bool cur = g_pingOn.exchange(on);
    if (on == cur) return;
    if (on) { g_ping = -1; int gen = ++g_pingGen; std::thread(pingLoop, gen).detach(); }
    else { ++g_pingGen; g_ping = -1; }
}
void sysInit() {}
void sysShutdown() { g_stop = true; ++g_pingGen; }

static ULARGE_INTEGER ftVal(const FILETIME& f) { ULARGE_INTEGER u; u.LowPart = f.dwLowDateTime; u.HighPart = f.dwHighDateTime; return u; }
static double g_cpu = 0; static bool g_cpuInit = false; static ULONGLONG g_prevIdle = 0, g_prevK = 0, g_prevU = 0;
static PDH_HQUERY g_pdh = nullptr; static PDH_HCOUNTER g_gpuCounter = nullptr, g_tempCounter = nullptr, g_diskRCounter = nullptr, g_diskWCounter = nullptr; static bool g_gpuInit = false;
static ULONGLONG g_prevNetMs = 0; static unsigned long long g_prevIn = 0, g_prevOut = 0; static double g_down = 0, g_up = 0;

static void ensurePdh() {
    if (g_gpuInit) return; g_gpuInit = true;
    if (PdhOpenQueryW(nullptr, 0, &g_pdh) != ERROR_SUCCESS) { g_pdh = nullptr; return; }
    if (PdhAddEnglishCounterW(g_pdh, L"\\GPU Engine(*)\\Utilization Percentage", 0, &g_gpuCounter) != ERROR_SUCCESS) g_gpuCounter = nullptr;
    if (PdhAddEnglishCounterW(g_pdh, L"\\Thermal Zone Information(*)\\Temperature", 0, &g_tempCounter) != ERROR_SUCCESS) g_tempCounter = nullptr;
    if (PdhAddEnglishCounterW(g_pdh, L"\\PhysicalDisk(_Total)\\Disk Read Bytes/sec", 0, &g_diskRCounter) != ERROR_SUCCESS) g_diskRCounter = nullptr;
    if (PdhAddEnglishCounterW(g_pdh, L"\\PhysicalDisk(_Total)\\Disk Write Bytes/sec", 0, &g_diskWCounter) != ERROR_SUCCESS) g_diskWCounter = nullptr;
    if (!g_gpuCounter && !g_tempCounter && !g_diskRCounter) { PdhCloseQuery(g_pdh); g_pdh = nullptr; return; }
    PdhCollectQueryData(g_pdh);
}
static void collectPdh() { ensurePdh(); if (g_pdh) PdhCollectQueryData(g_pdh); }
static double readGpu() {
    if (!g_pdh || !g_gpuCounter) return -1;
    DWORD sz = 0, items = 0; PDH_FMT_COUNTERVALUE_ITEM_W* arr = nullptr;
    PDH_STATUS st = PdhGetFormattedCounterArrayW(g_gpuCounter, PDH_FMT_DOUBLE, &sz, &items, nullptr);
    if (st != PDH_MORE_DATA || sz == 0) return -1;
    arr = (PDH_FMT_COUNTERVALUE_ITEM_W*)malloc(sz);
    if (!arr) return -1;
    st = PdhGetFormattedCounterArrayW(g_gpuCounter, PDH_FMT_DOUBLE, &sz, &items, arr);
    double sum = 0; DWORD count = 0;
    if (st == ERROR_SUCCESS) {
        for (DWORD i = 0; i < items; ++i)
            if (arr[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || arr[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA) { sum += arr[i].FmtValue.doubleValue; ++count; }
    }
    free(arr);
    if (count == 0) return -1;
    if (sum < 0) sum = 0; if (sum > 100) sum = 100; return sum;
}
// ACPI thermal zone temperature (Kelvin from PDH, converted to Celsius); works without elevation.
static double readCpuTemp() {
    if (!g_pdh || !g_tempCounter) return -1;
    DWORD sz = 0, items = 0; PDH_FMT_COUNTERVALUE_ITEM_W* arr = nullptr;
    PDH_STATUS st = PdhGetFormattedCounterArrayW(g_tempCounter, PDH_FMT_DOUBLE, &sz, &items, nullptr);
    if (st != PDH_MORE_DATA || sz == 0) return -1;
    arr = (PDH_FMT_COUNTERVALUE_ITEM_W*)malloc(sz);
    if (!arr) return -1;
    st = PdhGetFormattedCounterArrayW(g_tempCounter, PDH_FMT_DOUBLE, &sz, &items, arr);
    double best = -1;
    if (st == ERROR_SUCCESS) {
        for (DWORD i = 0; i < items; ++i) {
            if (arr[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA && arr[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) continue;
            double c = arr[i].FmtValue.doubleValue - 273.15;
            if (c >= 5 && c <= 115 && c > best) best = c;
        }
    }
    free(arr);
    return best;
}
// Total physical disk throughput (bytes/sec) for the whole machine.
static bool readDisk(double& rd, double& wr) {
    if (!g_pdh || !g_diskRCounter || !g_diskWCounter) return false;
    PDH_FMT_COUNTERVALUE a{}, b{};
    if (PdhGetFormattedCounterValue(g_diskRCounter, PDH_FMT_DOUBLE, nullptr, &a) != ERROR_SUCCESS) return false;
    if (PdhGetFormattedCounterValue(g_diskWCounter, PDH_FMT_DOUBLE, nullptr, &b) != ERROR_SUCCESS) return false;
    if (a.CStatus != PDH_CSTATUS_VALID_DATA && a.CStatus != PDH_CSTATUS_NEW_DATA) return false;
    if (b.CStatus != PDH_CSTATUS_VALID_DATA && b.CStatus != PDH_CSTATUS_NEW_DATA) return false;
    rd = a.doubleValue < 0 ? 0 : a.doubleValue; wr = b.doubleValue < 0 ? 0 : b.doubleValue;
    return true;
}
// GPU temperature through NVML (NVIDIA drivers ship nvml.dll; loaded lazily on the performance page only).
typedef int (*nvmlInit_t)();
typedef int (*nvmlDeviceGetCount_t)(unsigned int*);
typedef int (*nvmlDeviceGetHandleByIndex_t)(unsigned int, void**);
typedef int (*nvmlDeviceGetTemperature_t)(void*, int, unsigned int*);
static bool g_nvmlTried = false; static HMODULE g_nvmlMod = nullptr; static nvmlDeviceGetTemperature_t g_nvmlTemp = nullptr; static void* g_nvmlDev = nullptr;
static uint64_t g_nvmlLast = 0, g_nvmlRetryAt = 0; static double g_nvmlCached = -1;
static double readGpuTemp() {
    // NVML polling is throttled to once every 2 s; the cached value is returned in between.
    uint64_t now = GetTickCount64();
    if (g_nvmlLast && now - g_nvmlLast < 2000) return g_nvmlCached;
    g_nvmlLast = now; g_nvmlCached = -1;
    if (!g_nvmlTried) {
        if (now < g_nvmlRetryAt) return -1;
        g_nvmlTried = true;
        g_nvmlMod = LoadLibraryW(L"nvml.dll");
        if (g_nvmlMod) {
            auto init = (nvmlInit_t)GetProcAddress(g_nvmlMod, "nvmlInit_v2");
            auto cnt = (nvmlDeviceGetCount_t)GetProcAddress(g_nvmlMod, "nvmlDeviceGetCount_v2");
            auto hnd = (nvmlDeviceGetHandleByIndex_t)GetProcAddress(g_nvmlMod, "nvmlDeviceGetHandleByIndex_v2");
            g_nvmlTemp = (nvmlDeviceGetTemperature_t)GetProcAddress(g_nvmlMod, "nvmlDeviceGetTemperature");
            unsigned int n = 0; void* dev = nullptr;
            if (init && cnt && hnd && g_nvmlTemp && init() == 0 && cnt(&n) == 0 && n > 0 && hnd(0, &dev) == 0 && dev) g_nvmlDev = dev;
            if (!g_nvmlDev) { FreeLibrary(g_nvmlMod); g_nvmlMod = nullptr; g_nvmlTemp = nullptr; }
        }
        if (!g_nvmlDev) { g_nvmlTried = false; g_nvmlRetryAt = now + 30000; } // retry every 30 s if the driver was not ready
    }
    if (!g_nvmlDev || !g_nvmlTemp) return -1;
    unsigned int t = 0;
    if (g_nvmlTemp(g_nvmlDev, 0, &t) != 0) return -1;
    g_nvmlCached = (t >= 1 && t <= 120) ? (double)t : -1;
    return g_nvmlCached;
}
void sysReleaseTemps() {
    if (g_nvmlMod) {
        auto sd = (int (*)())GetProcAddress(g_nvmlMod, "nvmlShutdown");
        if (sd) sd();
        FreeLibrary(g_nvmlMod);
    }
    g_nvmlMod = nullptr; g_nvmlTemp = nullptr; g_nvmlDev = nullptr; g_nvmlTried = false; g_nvmlLast = 0; g_nvmlCached = -1; g_nvmlRetryAt = 0;
}
SysMetrics sysSample(bool withTemps) {
    SysMetrics m;
    FILETIME i, k, u; GetSystemTimes(&i, &k, &u);
    ULONGLONG iv = ftVal(i).QuadPart, kv = ftVal(k).QuadPart, uv = ftVal(u).QuadPart;
    if (g_cpuInit) {
        ULONGLONG di = iv - g_prevIdle, dk = kv - g_prevK, du = uv - g_prevU, tot = dk + du;
        if (tot > 0) g_cpu = (double)(tot - di) * 100.0 / (double)tot;
        if (g_cpu < 0) g_cpu = 0; if (g_cpu > 100) g_cpu = 100;
    }
    g_prevIdle = iv; g_prevK = kv; g_prevU = uv; g_cpuInit = true; m.cpu = g_cpu; m.hasCpu = true;
    MEMORYSTATUSEX ms; ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) { m.memPct = (double)ms.ullTotalPhys ? (double)(ms.ullTotalPhys - ms.ullAvailPhys) * 100.0 / (double)ms.ullTotalPhys : 0; m.memTotalGB = ms.ullTotalPhys / 1073741824.0; m.memUsedGB = (ms.ullTotalPhys - ms.ullAvailPhys) / 1073741824.0; }
    collectPdh();
    m.gpu = readGpu(); m.hasGpu = m.gpu >= 0;
    if (withTemps) {
        m.cpuTemp = readCpuTemp(); m.hasCpuTemp = m.cpuTemp >= 0;
        m.gpuTemp = readGpuTemp(); m.hasGpuTemp = m.gpuTemp >= 0;
        m.hasDisk = readDisk(m.diskRead, m.diskWrite);
    }
    ULONG sz = 0; GetIfTable(nullptr, &sz, FALSE);
    if (sz > 0) {
        std::vector<BYTE> buf(sz); auto* tbl = (PMIB_IFTABLE)buf.data();
        if (GetIfTable(tbl, &sz, FALSE) == NO_ERROR) {
            unsigned long long in = 0, out = 0; bool any = false;
            for (DWORD j = 0; j < tbl->dwNumEntries; ++j) {
                auto& r = tbl->table[j];
                if (r.dwType == IF_TYPE_SOFTWARE_LOOPBACK || r.dwOperStatus != MIB_IF_OPER_STATUS_OPERATIONAL) continue;
                in += r.dwInOctets; out += r.dwOutOctets; any = true;
            }
            ULONGLONG now = GetTickCount64();
            if (any && g_prevNetMs && now > g_prevNetMs) {
                double dt = (now - g_prevNetMs) / 1000.0;
                g_down = in >= g_prevIn ? (in - g_prevIn) / dt : 0; g_up = out >= g_prevOut ? (out - g_prevOut) / dt : 0;
            }
            g_prevIn = in; g_prevOut = out; g_prevNetMs = now; m.hasNet = any;
        }
    }
    m.netDown = g_down; m.netUp = g_up; m.ping = g_ping.load();
    return m;
}

// ---------- WASAPI volume ----------
static IMMDeviceEnumerator* g_enum = nullptr;
static IMMDevice* defaultRender() {
    if (!g_enum) { CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&g_enum); }
    if (!g_enum) return nullptr;
    IMMDevice* dev = nullptr; g_enum->GetDefaultAudioEndpoint(eRender, eConsole, &dev); return dev;
}
static IAudioSessionControl2* sessionByPid(IAudioSessionManager2* mgr, unsigned long pid, ISimpleAudioVolume** vol) {
    IAudioSessionEnumerator* en = nullptr; if (!mgr || FAILED(mgr->GetSessionEnumerator(&en))) return nullptr;
    int n = 0; en->GetCount(&n); IAudioSessionControl2* found = nullptr;
    for (int i = 0; i < n && !found; ++i) {
        IAudioSessionControl* ctl = nullptr; if (FAILED(en->GetSession(i, &ctl))) continue;
        IAudioSessionControl2* c2 = nullptr; DWORD p = 0;
        if (SUCCEEDED(ctl->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&c2)) && c2) {
            c2->GetProcessId(&p);
            if (p == pid) { found = c2; if (vol) c2->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)vol); else c2->Release(); if (!vol) { c2 = nullptr; } }
            else c2->Release();
        }
        ctl->Release();
    }
    en->Release(); return found;
}
VolInfo volRead() {
    VolInfo v; IMMDevice* dev = defaultRender(); if (!dev) return v;
    IAudioEndpointVolume* ep = nullptr;
    if (SUCCEEDED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&ep)) && ep) {
        ep->GetMasterVolumeLevelScalar(&v.master); BOOL mute = FALSE; ep->GetMute(&mute); v.muted = mute != 0; v.ok = true; ep->Release();
    }
    IAudioSessionManager2* mgr = nullptr;
    if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr)) && mgr) {
        IAudioSessionEnumerator* en = nullptr;
        if (SUCCEEDED(mgr->GetSessionEnumerator(&en))) {
            int n = 0; en->GetCount(&n);
            for (int i = 0; i < n; ++i) {
                IAudioSessionControl* ctl = nullptr; if (FAILED(en->GetSession(i, &ctl))) continue;
                IAudioSessionControl2* c2 = nullptr; ISimpleAudioVolume* sv = nullptr; DWORD pid = 0;
                if (SUCCEEDED(ctl->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&c2)) && SUCCEEDED(c2->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)&sv))) {
                    c2->GetProcessId(&pid);
                    if (pid != 0) {
                        VolSession s; s.pid = pid; sv->GetMasterVolume(&s.volume); BOOL mute = FALSE; sv->GetMute(&mute); s.muted = mute != 0;
                        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                        if (h) { wchar_t b[MAX_PATH]; DWORD sz = MAX_PATH; if (QueryFullProcessImageNameW(h, 0, b, &sz)) { std::wstring full = b; s.exe = full; auto p = full.find_last_of(L'\\'); s.name = p == std::wstring::npos ? full : full.substr(p + 1); } CloseHandle(h); }
                        if (s.name.empty()) s.name = L"PID " + std::to_wstring(pid);
                        v.sessions.push_back(s);
                    }
                    sv->Release();
                }
                if (c2) c2->Release(); ctl->Release();
            }
            en->Release();
        }
        mgr->Release();
    }
    dev->Release(); return v;
}
bool volSetMaster(float val) {
    IMMDevice* dev = defaultRender(); if (!dev) return false; IAudioEndpointVolume* ep = nullptr; bool ok = false;
    if (SUCCEEDED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&ep)) && ep) { ok = SUCCEEDED(ep->SetMasterVolumeLevelScalar(val, nullptr)); ep->Release(); }
    dev->Release(); return ok;
}
bool volSetMasterMute(bool m) {
    IMMDevice* dev = defaultRender(); if (!dev) return false; IAudioEndpointVolume* ep = nullptr; bool ok = false;
    if (SUCCEEDED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&ep)) && ep) { ok = SUCCEEDED(ep->SetMute(m, nullptr)); ep->Release(); }
    dev->Release(); return ok;
}
bool volSetSessionVolume(unsigned long pid, float val) {
    IMMDevice* dev = defaultRender(); if (!dev) return false; IAudioSessionManager2* mgr = nullptr; bool ok = false;
    if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr)) && mgr) {
        ISimpleAudioVolume* sv = nullptr; sessionByPid(mgr, pid, &sv);
        if (sv) { ok = SUCCEEDED(sv->SetMasterVolume(val, nullptr)); sv->Release(); }
        mgr->Release();
    }
    dev->Release(); return ok;
}
bool volToggleSessionMute(unsigned long pid) {
    IMMDevice* dev = defaultRender(); if (!dev) return false; IAudioSessionManager2* mgr = nullptr; bool ok = false;
    if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr)) && mgr) {
        ISimpleAudioVolume* sv = nullptr; sessionByPid(mgr, pid, &sv);
        if (sv) { BOOL mute = FALSE; sv->GetMute(&mute); ok = SUCCEEDED(sv->SetMute(!mute, nullptr)); sv->Release(); }
        mgr->Release();
    }
    dev->Release(); return ok;
}

// ---------- HTTP / weather ----------
static bool httpGet(const std::wstring& host, const std::wstring& path, std::string& out) {
    out.clear();
    HINTERNET h = WinHttpOpen(L"Secondary/2.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!h) h = WinHttpOpen(L"Secondary/2.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!h) return false;
    WinHttpSetTimeouts(h, 5000, 5000, 8000, 8000);
    HINTERNET c = WinHttpConnect(h, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    bool ok = false;
    if (c) {
        HINTERNET r = WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (r && WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
            DWORD status = 0, sz = sizeof(status);
            WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &sz, nullptr);
            if (status == 200) {
                ok = true; DWORD avail = 0;
                while (WinHttpQueryDataAvailable(r, &avail) && avail > 0 && out.size() < 512 * 1024) {
                    std::string buf(avail, 0); DWORD got = 0;
                    if (!WinHttpReadData(r, buf.data(), avail, &got) || !got) break;
                    out.append(buf.data(), got);
                }
            }
        }
        if (r) WinHttpCloseHandle(r);
        WinHttpCloseHandle(c);
    }
    WinHttpCloseHandle(h); return ok;
}
static std::wstring codeDesc(int c) {
    switch (c) {
    case 0: return L"晴"; case 1: return L"晴间多云"; case 2: return L"多云"; case 3: return L"阴";
    case 45: case 48: return L"雾"; case 51: case 53: case 55: return L"毛毛雨"; case 56: case 57: return L"冻毛毛雨";
    case 61: return L"小雨"; case 63: return L"中雨"; case 65: return L"大雨"; case 66: case 67: return L"冻雨";
    case 71: return L"小雪"; case 73: return L"中雪"; case 75: return L"大雪"; case 77: return L"米雪";
    case 80: return L"阵雨"; case 81: return L"强阵雨"; case 82: return L"暴雨"; case 85: case 86: return L"阵雪";
    case 95: return L"雷阵雨"; case 96: case 99: return L"雷暴伴冰雹"; default: return L"未知";
    }
}
static std::wstring g_weatherKey;
void sysWeatherConfigure(const std::wstring& apiKey) { g_weatherKey = apiKey; }

WeatherData fetchWeather(double lat, double lon) {
    WeatherData w;
    if (!g_weatherKey.empty()) {
        wchar_t path[768]; swprintf(path, 768, L"/v7/weather/now?location=%.4f,%.4f&key=%s", lon, lat, g_weatherKey.c_str());
        std::string body;
        if (httpGet(L"devapi.qweather.com", path, body)) {
            const J& now = jsonParse(body).at(L"now");
            if (now.t == J::Obj) {
                w.ok = true; w.temp = now.numv(L"temp"); w.feel = now.numv(L"feelsLike");
                w.hum = now.numv(L"humidity"); w.wind = now.numv(L"windSpeed"); w.desc = now.ws(L"text");
                return w;
            }
        }
    }
    wchar_t path[512]; swprintf(path, 512, L"/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,weather_code&timezone=auto", lat, lon);
    std::string body;
    if (!httpGet(L"api.open-meteo.com", path, body)) { w.err = L"无法连接天气服务"; return w; }
    J j = jsonParse(body); const J& cur = j.at(L"current");
    if (cur.t != J::Obj) { w.err = L"天气数据格式错误"; return w; }
    w.ok = true; w.temp = cur.numv(L"temperature_2m"); w.feel = cur.numv(L"apparent_temperature"); w.hum = cur.numv(L"relative_humidity_2m"); w.wind = cur.numv(L"wind_speed_10m");
    w.desc = codeDesc((int)cur.numv(L"weather_code", -1)); return w;
}
bool geocode(const std::wstring& city, double& lat, double& lon, std::wstring& name, std::wstring& region, std::wstring& country) {
    std::wstring enc;
    for (wchar_t c : city) {
        if (iswalnum(c) || c == L'-' || c == L'_' || c == L'.') enc += c;
        else { char b[8]; sprintf(b, "%%%02X", (unsigned)(c & 0xFF)); (void)b; }
    }
    // proper UTF-8 percent encoding
    std::string u = jNarrow(city); std::string q;
    for (unsigned char c : u) { if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') q += (char)c; else { char b[8]; sprintf(b, "%%%02X", c); q += b; } }
    std::string path = "/v1/search?name=" + q + "&count=1&language=zh&format=json";
    std::string body; if (!httpGet(L"geocoding-api.open-meteo.com", jWiden(path), body)) return false;
    J j = jsonParse(body); const J& arr = j.at(L"results");
    if (arr.t != J::Arr || arr.a.empty()) return false;
    const J& r = arr.a[0]; lat = r.numv(L"latitude"); lon = r.numv(L"longitude"); name = r.ws(L"name"); region = r.ws(L"admin1"); country = r.ws(L"country"); return !name.empty();
}

void runShortcutTarget(const std::wstring& target, const std::wstring& args, const std::wstring& wd) {
    ShellExecuteW(nullptr, L"open", target.c_str(), args.empty() ? nullptr : args.c_str(), wd.empty() ? nullptr : wd.c_str(), SW_SHOWNORMAL);
}
bool startupEnabled() {
    HKEY k; wchar_t b[1024]; DWORD sz = sizeof(b), ty = 0; bool on = false;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &k) == ERROR_SUCCESS) {
        if (RegQueryValueExW(k, L"Secondary", nullptr, &ty, (BYTE*)b, &sz) == ERROR_SUCCESS && ty == REG_SZ) on = true;
        RegCloseKey(k);
    }
    return on;
}
void setStartup(bool on) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
    if (on) { std::wstring v = L"\"" + exePath() + L"\" --background"; RegSetValueExW(k, L"Secondary", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t))); }
    else RegDeleteValueW(k, L"Secondary");
    RegCloseKey(k);
}
