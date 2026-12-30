// Media (SMTC) and Bluetooth LE battery workers implemented with C++/WinRT on background MTA threads.
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Storage.Streams.h>
#include "media_bt.h"
#include <atomic>
#include <mutex>
#include <thread>

using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::Devices::Bluetooth;
using namespace winrt::Windows::Devices::Bluetooth::GenericAttributeProfile;
using namespace winrt::Windows::Devices::Enumeration;
using namespace winrt::Windows::Storage::Streams;

static std::mutex g_mtx;
static MediaSnapshot g_media;
static std::vector<BtDevice> g_bt;
static HWND g_hwnd = nullptr;
static HANDLE g_mediaEv = nullptr, g_btEv = nullptr;
static std::atomic<bool> g_mediaActive{ false }, g_btActive{ false }, g_stop{ false };
static std::atomic<int> g_mediaCmd{ 0 };
static std::atomic<bool> g_mediaThreadOn{ false }, g_btThreadOn{ false };

// ---------- media ----------
static void mediaLoop() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    GlobalSystemMediaTransportControlsSessionManager mgr{ nullptr };
    std::wstring artKey; std::string artBytes; uint64_t artRev = 0;
    while (!g_stop) {
        if (!g_mediaActive) { WaitForSingleObject(g_mediaEv, 1000); continue; }
        int cmd = 0; bool changed = false;
        try {
            if (!mgr) mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
            cmd = g_mediaCmd.exchange(0);
            auto session = mgr.GetCurrentSession();
            if (cmd && session) {
                if (cmd == 1) session.TryTogglePlayPauseAsync().get();
                else if (cmd == 2) session.TrySkipNextAsync().get();
                else if (cmd == 3) session.TrySkipPreviousAsync().get();
            }
            MediaSnapshot snap;
            if (session) {
                auto props = session.TryGetMediaPropertiesAsync().get();
                snap.has = true;
                snap.title = props.Title().c_str();
                snap.artist = props.Artist().c_str();
                auto pb = session.GetPlaybackInfo();
                snap.playing = pb.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                auto ctrls = pb.Controls();
                snap.canPrev = ctrls.IsPreviousEnabled();
                snap.canNext = ctrls.IsNextEnabled();
                snap.canToggle = ctrls.IsPlayPauseToggleEnabled() || (snap.playing ? ctrls.IsPauseEnabled() : ctrls.IsPlayEnabled());
                auto tl = session.GetTimelineProperties();
                snap.posMs = tl.Position().count() / 10000;
                snap.durMs = tl.EndTime().count() / 10000;
                // album cover: fetched once per track; only copied into the snapshot when it changes
                std::wstring key = snap.title + L"|" + snap.artist;
                bool artChanged = (key != artKey);
                if (artChanged) {
                    artKey = key; artBytes.clear();
                    try {
                        auto thumb = props.Thumbnail();
                        if (thumb) {
                            auto stream = thumb.OpenReadAsync().get();
                            if (stream && stream.Size() > 0 && stream.Size() <= 2000000) {
                                uint32_t sz = (uint32_t)stream.Size();
                                DataReader rd(stream.GetInputStreamAt(0));
                                if (rd.LoadAsync(sz).get() == sz) {
                                    artBytes.resize(sz);
                                    rd.ReadBytes(winrt::array_view<uint8_t>((uint8_t*)artBytes.data(), (uint8_t*)artBytes.data() + sz));
                                }
                            }
                        }
                    } catch (...) { artBytes.clear(); }
                    ++artRev;
                }
                if (artChanged) snap.artwork = artBytes;
                snap.artworkRev = artRev;
            } else { artKey.clear(); artBytes.clear(); ++artRev; }
            { std::lock_guard<std::mutex> lk(g_mtx); g_media = snap; }
            changed = true;
        } catch (...) {
            mgr = nullptr;
            std::lock_guard<std::mutex> lk(g_mtx);
            if (g_media.has || !g_media.err) { g_media = MediaSnapshot{}; g_media.err = true; changed = true; }
        }
        if (changed && g_hwnd) PostMessageW(g_hwnd, WM_MEDIA, 0, 0);
        WaitForSingleObject(g_mediaEv, cmd ? 200 : 1500);
    }
    winrt::uninit_apartment();
}

void mediaStart(HWND hwnd) {
    g_hwnd = hwnd;
    if (!g_mediaEv) g_mediaEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (g_mediaThreadOn.exchange(true)) return;
    std::thread(mediaLoop).detach();
}
void mediaSetActive(bool active) {
    g_mediaActive = active;
    if (g_mediaEv) SetEvent(g_mediaEv);
}
void mediaCommand(int cmd) {
    g_mediaCmd = cmd;
    if (g_mediaEv) SetEvent(g_mediaEv);
}
MediaSnapshot mediaRead() {
    std::lock_guard<std::mutex> lk(g_mtx);
    return g_media;
}

// ---------- bluetooth LE battery ----------
static void btLoop() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    const winrt::guid kBatteryService(L"0000180f-0000-1000-8000-00805f9b34fb");
    const winrt::guid kBatteryLevel(L"00002a19-0000-1000-8000-00805f9b34fb");
    while (!g_stop) {
        if (!g_btActive) { WaitForSingleObject(g_btEv, 500); continue; }
        std::vector<BtDevice> list;
        try {
            auto sel = BluetoothLEDevice::GetDeviceSelectorFromConnectionStatus(BluetoothConnectionStatus::Connected);
            auto infos = DeviceInformation::FindAllAsync(sel).get();
            for (auto const& di : infos) {
                if (g_stop || !g_btActive) break;
                try {
                    auto dev = BluetoothLEDevice::FromIdAsync(di.Id()).get();
                    if (!dev) continue;
                    auto svcRes = dev.GetGattServicesForUuidAsync(kBatteryService, BluetoothCacheMode::Uncached).get();
                    if (svcRes.Status() != GattCommunicationStatus::Success) continue;
                    int level = -1;
                    for (auto const& svc : svcRes.Services()) {
                        auto chrRes = svc.GetCharacteristicsForUuidAsync(kBatteryLevel, BluetoothCacheMode::Uncached).get();
                        if (chrRes.Status() != GattCommunicationStatus::Success) continue;
                        for (auto const& chr : chrRes.Characteristics()) {
                            auto rd = chr.ReadValueAsync(BluetoothCacheMode::Uncached).get();
                            if (rd.Status() != GattCommunicationStatus::Success) continue;
                            auto buf = rd.Value();
                            if (!buf || buf.Length() < 1) continue;
                            DataReader dr = DataReader::FromBuffer(buf);
                            uint8_t b = dr.ReadByte();
                            level = (int)b; break;
                        }
                        if (level >= 0) break;
                    }
                    if (level >= 0 && level <= 100) {
                        BtDevice d; std::wstring nm = di.Name().c_str();
                        if (nm.empty()) nm = L"蓝牙设备";
                        d.name = nm; d.pct = level; list.push_back(d);
                    }
                } catch (...) {}
            }
        } catch (...) {}
        { std::lock_guard<std::mutex> lk(g_mtx); g_bt = list; }
        if (g_hwnd) PostMessageW(g_hwnd, WM_BT, 0, 0);
        WaitForSingleObject(g_btEv, 60000);
    }
    winrt::uninit_apartment();
}

void btStart(HWND hwnd) {
    g_hwnd = hwnd;
    if (!g_btEv) g_btEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (g_btThreadOn.exchange(true)) return;
    std::thread(btLoop).detach();
}
void btSetActive(bool active) {
    g_btActive = active;
    if (g_btEv) SetEvent(g_btEv);
}
std::vector<BtDevice> btRead() {
    std::lock_guard<std::mutex> lk(g_mtx);
    return g_bt;
}

void mediaBtStop() {
    g_stop = true;
    if (g_mediaEv) SetEvent(g_mediaEv);
    if (g_btEv) SetEvent(g_btEv);
}
