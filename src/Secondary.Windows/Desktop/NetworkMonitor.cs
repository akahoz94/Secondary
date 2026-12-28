using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;

namespace Secondary.Desktop;

public sealed record NetworkSnapshot(string AdapterName, string AdapterKind, bool Connected, string? Ssid, int? SignalPercent,
    string? IPv4, string? Gateway, double DownloadBytesPerSecond, double UploadBytesPerSecond, long? LatencyMs, string? Error);

// Samples the active network adapter for realtime throughput and connection details.
// Wi-Fi SSID and signal quality come from the native WLAN API (locale independent, cached briefly);
// throughput is derived from the adapter's IP statistics between two samples.
public sealed class NetworkMonitor
{
    private readonly Dictionary<string, (long Received, long Sent, long Time)> counters = new();
    private long wifiAt;
    private WifiInfo? wifi;

    public void Reset() { counters.Clear(); wifiAt = 0; wifi = null; }

    public NetworkSnapshot Sample()
    {
        var now = Stopwatch.GetTimestamp();
        NetworkInterface[] adapters;
        try
        {
            adapters = NetworkInterface.GetAllNetworkInterfaces()
                .Where(n => n.OperationalStatus == OperationalStatus.Up &&
                    n.NetworkInterfaceType is not (NetworkInterfaceType.Loopback or NetworkInterfaceType.Tunnel))
                .ToArray();
        }
        catch (NetworkInformationException) { return new NetworkSnapshot("网络", "", false, null, null, null, null, 0, 0, null, "无法读取网络界面清单。"); }

        if (wifiAt == 0 || Stopwatch.GetElapsedTime(wifiAt, now).TotalSeconds >= 5)
        {
            wifi = ReadWifi();
            wifiAt = now;
        }

        double down = 0, up = 0;
        var valid = false;
        foreach (var adapter in adapters)
        {
            try
            {
                var stats = adapter.GetIPStatistics();
                if (counters.TryGetValue(adapter.Id, out var old))
                {
                    var elapsed = Stopwatch.GetElapsedTime(old.Time, now).TotalSeconds;
                    if (elapsed > 0)
                    {
                        var received = Math.Max(0, stats.BytesReceived - old.Received) / elapsed;
                        var sent = Math.Max(0, stats.BytesSent - old.Sent) / elapsed;
                        down += received; up += sent; valid = true;
                    }
                }
                counters[adapter.Id] = (stats.BytesReceived, stats.BytesSent, now);
            }
            catch (NetworkInformationException) { counters.Remove(adapter.Id); }
        }
        var ids = adapters.Select(a => a.Id).ToHashSet();
        foreach (var id in counters.Keys.Where(k => !ids.Contains(k)).ToArray()) counters.Remove(id);

        if (adapters.Length == 0)
            return new NetworkSnapshot("未连接", "", false, null, null, null, null, 0, 0, null, "没有活动的网络连接。");

        // Prefer the adapter that is actually carrying traffic (Wi-Fi when connected, otherwise wired).
        var primary = adapters.FirstOrDefault(a => a.NetworkInterfaceType == NetworkInterfaceType.Wireless80211 && wifi?.Ssid is not null)
            ?? adapters.FirstOrDefault(a => a.NetworkInterfaceType is NetworkInterfaceType.Ethernet or NetworkInterfaceType.GigabitEthernet)
            ?? adapters[0];
        var props = primary.GetIPProperties();
        var ipv4 = props.UnicastAddresses.FirstOrDefault(a => a.Address.AddressFamily == AddressFamily.InterNetwork)?.Address.ToString();
        var gateway = props.GatewayAddresses.FirstOrDefault(g => g.Address.AddressFamily == AddressFamily.InterNetwork)?.Address.ToString();
        var kind = primary.NetworkInterfaceType switch
        {
            NetworkInterfaceType.Wireless80211 => "Wi-Fi",
            NetworkInterfaceType.Ethernet or NetworkInterfaceType.GigabitEthernet or NetworkInterfaceType.FastEthernetT or NetworkInterfaceType.FastEthernetFx => "以太网",
            _ => primary.NetworkInterfaceType.ToString()
        };
        var isWifi = primary.NetworkInterfaceType == NetworkInterfaceType.Wireless80211;
        return new NetworkSnapshot(primary.Name, kind, true,
            isWifi ? wifi?.Ssid : null, isWifi ? wifi?.Signal : null,
            ipv4, gateway, valid ? down : 0, valid ? up : 0, null, null);
    }

    public static async Task<long?> PingAsync(string? host, int timeoutMs = 1200)
    {
        if (string.IsNullOrWhiteSpace(host)) return null;
        try
        {
            using var ping = new Ping();
            var reply = await ping.SendPingAsync(host, timeoutMs).ConfigureAwait(false);
            return reply.Status == IPStatus.Success ? reply.RoundtripTime : null;
        }
        catch (Exception e) when (e is PingException or InvalidOperationException or SocketException or ArgumentException) { return null; }
    }

    private sealed record WifiInfo(string Ssid, int Signal);

    private static WifiInfo? ReadWifi()
    {
        var handle = IntPtr.Zero;
        try
        {
            if (WlanOpenHandle(2, IntPtr.Zero, out _, out handle) != 0 || handle == IntPtr.Zero) return null;
            if (WlanEnumInterfaces(handle, IntPtr.Zero, out var listPtr) != 0 || listPtr == IntPtr.Zero) return null;
            try
            {
                var count = Marshal.ReadInt32(listPtr);
                if (count <= 0) return null;
                var info = Marshal.PtrToStructure<WLAN_INTERFACE_INFO>(IntPtr.Add(listPtr, 8));
                if (info.isState != 1) return null;
                if (WlanQueryInterface(handle, ref info.InterfaceGuid, 7, IntPtr.Zero, out _, out var dataPtr, out _) != 0 || dataPtr == IntPtr.Zero) return null;
                try
                {
                    var attrs = Marshal.PtrToStructure<WLAN_CONNECTION_ATTRIBUTES>(dataPtr);
                    var association = attrs.wlanAssociationAttributes;
                    var ssidBytes = association.dot11Ssid.ucSSID;
                    var length = Math.Min((int)association.dot11Ssid.ucSSIDLength, 32);
                    var ssid = length > 0 && ssidBytes is not null ? Encoding.UTF8.GetString(ssidBytes, 0, length) : "";
                    return new WifiInfo(ssid, (int)Math.Clamp(association.wlanSignalQuality, 0u, 100u));
                }
                finally { WlanFreeMemory(dataPtr); }
            }
            finally { WlanFreeMemory(listPtr); }
        }
        catch (Exception e) when (e is DllNotFoundException or EntryPointNotFoundException or MarshalDirectiveException or ArgumentException) { return null; }
        finally { if (handle != IntPtr.Zero) WlanCloseHandle(handle, IntPtr.Zero); }
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct WLAN_INTERFACE_INFO
    {
        public Guid InterfaceGuid;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] public string strInterfaceDescription;
        public uint isState;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct DOT11_SSID
    {
        public uint ucSSIDLength;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = 32)] public byte[] ucSSID;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct WLAN_ASSOCIATION_ATTRIBUTES
    {
        public DOT11_SSID dot11Ssid;
        public uint dot11BssType;
        public uint dot11PhyType;
        public uint uDot11PhyIndex;
        public uint wlanSignalQuality;
        public uint ulRxRate;
        public uint ulTxRate;
    }

    // Only the leading part of WLAN_CONNECTION_ATTRIBUTES is read; the security block is not needed.
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct WLAN_CONNECTION_ATTRIBUTES
    {
        public uint isState;
        public uint wlanConnectionMode;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] public string strProfileName;
        public WLAN_ASSOCIATION_ATTRIBUTES wlanAssociationAttributes;
    }

    [DllImport("wlanapi.dll")]
    private static extern uint WlanOpenHandle(uint clientVersion, IntPtr reserved, out uint negotiatedVersion, out IntPtr clientHandle);
    [DllImport("wlanapi.dll")]
    private static extern uint WlanCloseHandle(IntPtr clientHandle, IntPtr reserved);
    [DllImport("wlanapi.dll")]
    private static extern uint WlanEnumInterfaces(IntPtr clientHandle, IntPtr reserved, out IntPtr interfaceList);
    [DllImport("wlanapi.dll")]
    private static extern uint WlanQueryInterface(IntPtr clientHandle, ref Guid interfaceGuid, int opcode, IntPtr reserved,
        out uint dataSize, out IntPtr data, out int opcodeValueType);
    [DllImport("wlanapi.dll")]
    private static extern void WlanFreeMemory(IntPtr memory);
}
