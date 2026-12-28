using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;

namespace Secondary.Desktop;

public sealed record AudioSession(string Id, uint ProcessId, string Name, float Volume, bool Muted, bool System, string? IconPath);
public sealed record MasterVolumeLevel(float Volume, bool Muted);

// Per-application volume control through the Windows Core Audio session APIs
// (IAudioSessionManager2 / ISimpleAudioVolume / IAudioEndpointVolume).
// All calls are synchronous and lightweight; failures (no audio device, protected
// process, session vanished) are reported as empty results / false instead of throwing.
public static class VolumeMixer
{
    private static readonly Guid ClsidMMDeviceEnumerator = new("BCDE0395-E52F-467C-8E3D-C4579291692E");
    private static readonly Guid IidAudioSessionManager2 = new("77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F");
    private static readonly Guid IidAudioEndpointVolume = new("5CDF2C82-841E-4546-9722-0CF74078229A");
    private const int ClsCtxAll = 23;
    private const int EDataFlowRender = 0;
    private const int ERoleConsole = 0;

    public static AudioSession[] GetSessions()
    {
        var result = new List<AudioSession>();
        IMMDeviceEnumerator? enumerator = null;
        IMMDevice? device = null;
        IAudioSessionManager2? manager = null;
        IAudioSessionEnumerator? sessions = null;
        try
        {
            var clsid = Type.GetTypeFromCLSID(ClsidMMDeviceEnumerator);
            if (clsid is null) return [];
            enumerator = (IMMDeviceEnumerator)Activator.CreateInstance(clsid)!;
            if (enumerator.GetDefaultAudioEndpoint(EDataFlowRender, ERoleConsole, out device) != 0 || device is null) return [];
            manager = Activate<IAudioSessionManager2>(device, IidAudioSessionManager2);
            if (manager is null || manager.GetSessionEnumerator(out sessions) != 0 || sessions is null) return [];
            if (sessions.GetCount(out var count) != 0) return [];
            var seen = new HashSet<uint>();
            for (var i = 0; i < count; i++)
            {
                IAudioSessionControl2? control = null;
                try
                {
                    if (sessions.GetSession(i, out control) != 0 || control is null) continue;
                    if (control.GetState(out var state) != 0 || state == AudioSessionState.Expired) continue;
                    if (control.GetSessionInstanceIdentifier(out var instanceId) != 0 || string.IsNullOrWhiteSpace(instanceId)) continue;
                    var isSystem = control.IsSystemSoundsSession() == 0;
                    control.GetProcessId(out var pid);
                    if (isSystem) pid = 0;
                    // One row per process: Windows mixer also groups an application's sessions.
                    if (!seen.Add(pid)) continue;
                    if (control is not ISimpleAudioVolume volume) continue;
                    if (volume.GetMasterVolume(out var level) != 0 || volume.GetMute(out var muted) != 0) continue;
                    var (name, icon) = isSystem ? ("系统声音", null) : DescribeProcess(pid);
                    result.Add(new AudioSession(instanceId, pid, name, Math.Clamp(level, 0f, 1f), muted, isSystem, icon));
                }
                catch (Exception e) when (e is COMException or InvalidCastException or UnauthorizedAccessException or ArgumentException) { }
                finally { if (control is not null) Marshal.ReleaseComObject(control); }
            }
        }
        catch (Exception e) when (e is COMException or InvalidCastException or UnauthorizedAccessException or TypeInitializationException or EntryPointNotFoundException) { return []; }
        finally
        {
            if (sessions is not null) Marshal.ReleaseComObject(sessions);
            if (manager is not null) Marshal.ReleaseComObject(manager);
            if (device is not null) Marshal.ReleaseComObject(device);
            if (enumerator is not null) Marshal.ReleaseComObject(enumerator);
        }
        result.Sort((a, b) => a.System != b.System ? a.System.CompareTo(b.System) : string.Compare(a.Name, b.Name, StringComparison.CurrentCultureIgnoreCase));
        return result.ToArray();
    }

    public static bool SetSessionVolume(string id, float volume)
    {
        var level = Math.Clamp(volume, 0f, 1f);
        var context = Guid.Empty;
        return WithSession(id, s => s.SetMasterVolume(level, ref context) == 0);
    }

    public static bool SetSessionMute(string id, bool mute)
    {
        var context = Guid.Empty;
        return WithSession(id, s => s.SetMute(mute, ref context) == 0);
    }

    public static MasterVolumeLevel? GetMaster()
    {
        IMMDeviceEnumerator? enumerator = null;
        IMMDevice? device = null;
        IAudioEndpointVolume? volume = null;
        try
        {
            var clsid = Type.GetTypeFromCLSID(ClsidMMDeviceEnumerator);
            if (clsid is null) return null;
            enumerator = (IMMDeviceEnumerator)Activator.CreateInstance(clsid)!;
            if (enumerator.GetDefaultAudioEndpoint(EDataFlowRender, ERoleConsole, out device) != 0 || device is null) return null;
            volume = Activate<IAudioEndpointVolume>(device, IidAudioEndpointVolume);
            if (volume is null) return null;
            if (volume.GetMasterVolumeLevelScalar(out var level) != 0 || volume.GetMute(out var muted) != 0) return null;
            return new MasterVolumeLevel(Math.Clamp(level, 0f, 1f), muted);
        }
        catch (Exception e) when (e is COMException or InvalidCastException or UnauthorizedAccessException or TypeInitializationException or EntryPointNotFoundException) { return null; }
        finally
        {
            if (volume is not null) Marshal.ReleaseComObject(volume);
            if (device is not null) Marshal.ReleaseComObject(device);
            if (enumerator is not null) Marshal.ReleaseComObject(enumerator);
        }
    }

    public static bool SetMasterVolume(float volume)
    {
        var level = Math.Clamp(volume, 0f, 1f);
        var context = Guid.Empty;
        return WithMaster(v => v.SetMasterVolumeLevelScalar(level, ref context) == 0);
    }

    public static bool SetMasterMute(bool mute)
    {
        var context = Guid.Empty;
        return WithMaster(v => v.SetMute(mute, ref context) == 0);
    }

    private static bool WithMaster(Func<IAudioEndpointVolume, bool> action)
    {
        IMMDeviceEnumerator? enumerator = null;
        IMMDevice? device = null;
        IAudioEndpointVolume? volume = null;
        try
        {
            var clsid = Type.GetTypeFromCLSID(ClsidMMDeviceEnumerator);
            if (clsid is null) return false;
            enumerator = (IMMDeviceEnumerator)Activator.CreateInstance(clsid)!;
            if (enumerator.GetDefaultAudioEndpoint(EDataFlowRender, ERoleConsole, out device) != 0 || device is null) return false;
            volume = Activate<IAudioEndpointVolume>(device, IidAudioEndpointVolume);
            return volume is not null && action(volume);
        }
        catch (Exception e) when (e is COMException or InvalidCastException or UnauthorizedAccessException or TypeInitializationException or EntryPointNotFoundException) { return false; }
        finally
        {
            if (volume is not null) Marshal.ReleaseComObject(volume);
            if (device is not null) Marshal.ReleaseComObject(device);
            if (enumerator is not null) Marshal.ReleaseComObject(enumerator);
        }
    }

    private static bool WithSession(string id, Func<ISimpleAudioVolume, bool> action)
    {
        IMMDeviceEnumerator? enumerator = null;
        IMMDevice? device = null;
        IAudioSessionManager2? manager = null;
        IAudioSessionEnumerator? sessions = null;
        try
        {
            var clsid = Type.GetTypeFromCLSID(ClsidMMDeviceEnumerator);
            if (clsid is null) return false;
            enumerator = (IMMDeviceEnumerator)Activator.CreateInstance(clsid)!;
            if (enumerator.GetDefaultAudioEndpoint(EDataFlowRender, ERoleConsole, out device) != 0 || device is null) return false;
            manager = Activate<IAudioSessionManager2>(device, IidAudioSessionManager2);
            if (manager is null || manager.GetSessionEnumerator(out sessions) != 0 || sessions is null) return false;
            if (sessions.GetCount(out var count) != 0) return false;
            for (var i = 0; i < count; i++)
            {
                IAudioSessionControl2? control = null;
                try
                {
                    if (sessions.GetSession(i, out control) != 0 || control is null) continue;
                    if (control.GetSessionInstanceIdentifier(out var instanceId) != 0 || !string.Equals(instanceId, id, StringComparison.Ordinal)) continue;
                    if (control.GetState(out var state) != 0 || state == AudioSessionState.Expired) continue;
                    return control is ISimpleAudioVolume volume && action(volume);
                }
                catch (Exception e) when (e is COMException or InvalidCastException or UnauthorizedAccessException or ArgumentException) { }
                finally { if (control is not null) Marshal.ReleaseComObject(control); }
            }
            return false;
        }
        catch (Exception e) when (e is COMException or InvalidCastException or UnauthorizedAccessException or TypeInitializationException or EntryPointNotFoundException) { return false; }
        finally
        {
            if (sessions is not null) Marshal.ReleaseComObject(sessions);
            if (manager is not null) Marshal.ReleaseComObject(manager);
            if (device is not null) Marshal.ReleaseComObject(device);
            if (enumerator is not null) Marshal.ReleaseComObject(enumerator);
        }
    }

    private static T? Activate<T>(IMMDevice device, Guid iid) where T : class
    {
        var ptr = IntPtr.Zero;
        try
        {
            if (device.Activate(ref iid, ClsCtxAll, IntPtr.Zero, out ptr) != 0 || ptr == IntPtr.Zero) return null;
            return Marshal.GetObjectForIUnknown(ptr) as T;
        }
        finally { if (ptr != IntPtr.Zero) Marshal.Release(ptr); }
    }

    private static (string Name, string? Path) DescribeProcess(uint pid)
    {
        if (pid == 0) return ("系统声音", null);
        try
        {
            using var process = Process.GetProcessById((int)pid);
            var path = TryGetPath(process);
            var name = string.IsNullOrWhiteSpace(path) ? process.ProcessName : Path.GetFileNameWithoutExtension(path);
            try
            {
                if (!string.IsNullOrWhiteSpace(path) && File.Exists(path))
                {
                    var description = FileVersionInfo.GetVersionInfo(path).FileDescription?.Trim();
                    if (!string.IsNullOrWhiteSpace(description)) name = description;
                }
            }
            catch (Exception) { }
            return (string.IsNullOrWhiteSpace(name) ? "未知应用" : name, path);
        }
        catch (Exception) { return ("未知应用", null); }
    }

    private static string? TryGetPath(Process process)
    {
        try { return process.MainModule?.FileName; }
        catch (Exception) { return null; }
    }

    internal enum AudioSessionState { Inactive = 0, Active = 1, Expired = 2 }

    [ComImport, Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IMMDeviceEnumerator
    {
        [PreserveSig] int EnumAudioEndpoints(int dataFlow, int stateMask, out IntPtr devices);
        [PreserveSig] int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice device);
    }

    [ComImport, Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IMMDevice
    {
        [PreserveSig] int Activate(ref Guid iid, int clsCtx, IntPtr activationParams, out IntPtr iface);
    }

    [ComImport, Guid("77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IAudioSessionManager2
    {
        [PreserveSig] int GetAudioSessionControl(ref Guid audioSessionGuid, uint streamFlags, out IntPtr sessionControl);
        [PreserveSig] int GetSimpleAudioVolume(ref Guid audioSessionGuid, uint streamFlags, out ISimpleAudioVolume audioVolume);
        [PreserveSig] int GetSessionEnumerator(out IAudioSessionEnumerator sessionEnum);
        [PreserveSig] int RegisterSessionNotification(IntPtr sessionNotification);
        [PreserveSig] int UnregisterSessionNotification(IntPtr sessionNotification);
        [PreserveSig] int RegisterDuckNotification([MarshalAs(UnmanagedType.LPWStr)] string sessionId, IntPtr duckNotification);
        [PreserveSig] int UnregisterDuckNotification(IntPtr duckNotification);
    }

    [ComImport, Guid("E2F5BB11-0570-40CA-ACDD-3AA01277DEE8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IAudioSessionEnumerator
    {
        [PreserveSig] int GetCount(out int sessionCount);
        [PreserveSig] int GetSession(int index, out IAudioSessionControl2 session);
    }

    [ComImport, Guid("BFB7FF88-7239-4FC9-8FA2-07C950BE9C6D"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IAudioSessionControl2
    {
        [PreserveSig] int GetState(out AudioSessionState state);
        [PreserveSig] int GetDisplayName([MarshalAs(UnmanagedType.LPWStr)] out string displayName);
        [PreserveSig] int SetDisplayName([MarshalAs(UnmanagedType.LPWStr)] string displayName, ref Guid eventContext);
        [PreserveSig] int GetIconPath([MarshalAs(UnmanagedType.LPWStr)] out string iconPath);
        [PreserveSig] int SetIconPath([MarshalAs(UnmanagedType.LPWStr)] string iconPath, ref Guid eventContext);
        [PreserveSig] int GetGroupingParam(out Guid groupingId);
        [PreserveSig] int SetGroupingParam(ref Guid groupingId, ref Guid eventContext);
        [PreserveSig] int RegisterAudioSessionNotification(IntPtr newNotifications);
        [PreserveSig] int UnregisterAudioSessionNotification(IntPtr newNotifications);
        [PreserveSig] int GetSessionIdentifier([MarshalAs(UnmanagedType.LPWStr)] out string retVal);
        [PreserveSig] int GetSessionInstanceIdentifier([MarshalAs(UnmanagedType.LPWStr)] out string retVal);
        [PreserveSig] int GetProcessId(out uint retVal);
        [PreserveSig] int IsSystemSoundsSession();
        [PreserveSig] int SetDuckingPreference([MarshalAs(UnmanagedType.Bool)] bool optOut);
    }

    [ComImport, Guid("87CE5498-68D6-44E5-9215-6DA47EF883D8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface ISimpleAudioVolume
    {
        [PreserveSig] int SetMasterVolume(float level, ref Guid eventContext);
        [PreserveSig] int GetMasterVolume(out float level);
        [PreserveSig] int SetMute([MarshalAs(UnmanagedType.Bool)] bool mute, ref Guid eventContext);
        [PreserveSig] int GetMute([MarshalAs(UnmanagedType.Bool)] out bool mute);
    }

    [ComImport, Guid("5CDF2C82-841E-4546-9722-0CF74078229A"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IAudioEndpointVolume
    {
        [PreserveSig] int RegisterControlChangeNotify(IntPtr notify);
        [PreserveSig] int UnregisterControlChangeNotify(IntPtr notify);
        [PreserveSig] int GetChannelCount(out uint channelCount);
        [PreserveSig] int SetMasterVolumeLevel(float level, ref Guid eventContext);
        [PreserveSig] int SetMasterVolumeLevelScalar(float level, ref Guid eventContext);
        [PreserveSig] int GetMasterVolumeLevel(out float level);
        [PreserveSig] int GetMasterVolumeLevelScalar(out float level);
        [PreserveSig] int SetChannelVolumeLevel(uint channel, float level, ref Guid eventContext);
        [PreserveSig] int SetChannelVolumeLevelScalar(uint channel, float level, ref Guid eventContext);
        [PreserveSig] int GetChannelVolumeLevel(uint channel, out float level);
        [PreserveSig] int GetChannelVolumeLevelScalar(uint channel, out float level);
        [PreserveSig] int SetMute([MarshalAs(UnmanagedType.Bool)] bool mute, ref Guid eventContext);
        [PreserveSig] int GetMute([MarshalAs(UnmanagedType.Bool)] out bool mute);
        [PreserveSig] int GetVolumeStepInfo(out uint step, out uint stepCount);
        [PreserveSig] int VolumeStepUp(ref Guid eventContext);
        [PreserveSig] int VolumeStepDown(ref Guid eventContext);
        [PreserveSig] int QueryHardwareSupport(out uint hardwareSupportMask);
        [PreserveSig] int GetVolumeRange(out float volumeMin, out float volumeMax, out float volumeIncrement);
    }
}
