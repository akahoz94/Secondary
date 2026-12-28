using System;
using System.Collections.Generic;
using System.Globalization;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;
using Secondary.Desktop;

namespace Secondary.App.Presentation;

// Network widget: realtime download/upload speed with a 60 second sparkline, adapter,
// Wi-Fi SSID and signal strength, IPv4/gateway and gateway ping latency.
public sealed partial class HomeUtilityWidget
{
    private const int NetworkSampleCount = 60;
    private NetworkMonitor? networkMonitor;
    private TextBlock? networkAdapter, networkDown, networkUp, networkWifi, networkDetail;
    private Canvas? networkGraph;
    private Polyline? networkDownLine, networkUpLine;
    private readonly List<double> networkDownSamples = new(), networkUpSamples = new();
    private long networkTickCount, networkLatencyMs = -1;
    private bool networkPinging;
    private string? LastIPv4;

    public string NetworkAdapterText => networkAdapter?.Text ?? "";

    private void RenderNetwork()
    {
        networkMonitor = new NetworkMonitor();
        var header = new DockPanel { Margin = new Thickness(0, 0, 0, 2) };
        var refresh = ActionButton("刷新", () => { networkMonitor?.Reset(); networkLatencyMs = -1; networkDownSamples.Clear(); networkUpSamples.Clear(); _ = RefreshNetworkAsync(); });
        refresh.MinHeight = 30; refresh.Height = 30; refresh.Padding = new Thickness(10, 0, 10, 0); refresh.FontSize = 12; refresh.Margin = new Thickness(0);
        AutomationProperties.SetName(refresh, "刷新网络状态");
        DockPanel.SetDock(refresh, Dock.Right); header.Children.Add(refresh);
        networkAdapter = new TextBlock { Text = "网络", FontSize = 13, VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis, FontWeight = FontWeights.SemiBold };
        networkAdapter.SetResourceReference(TextBlock.ForegroundProperty, "TextBrush");
        header.Children.Add(networkAdapter);
        body.Children.Add(header);

        var speeds = new Grid { Margin = new Thickness(0, 4, 0, 0) };
        speeds.ColumnDefinitions.Add(new ColumnDefinition());
        speeds.ColumnDefinitions.Add(new ColumnDefinition());
        networkDown = new TextBlock { Text = "↓ 0 B/s", FontSize = 20, FontFamily = new FontFamily("Bahnschrift"), TextTrimming = TextTrimming.CharacterEllipsis };
        networkDown.SetResourceReference(TextBlock.ForegroundProperty, "AccentBrush");
        speeds.Children.Add(networkDown);
        networkUp = new TextBlock { Text = "↑ 0 B/s", FontSize = 20, FontFamily = new FontFamily("Bahnschrift"), TextTrimming = TextTrimming.CharacterEllipsis, HorizontalAlignment = HorizontalAlignment.Right };
        networkUp.SetResourceReference(TextBlock.ForegroundProperty, "MutedBrush");
        Grid.SetColumn(networkUp, 1); speeds.Children.Add(networkUp);
        body.Children.Add(speeds);

        networkGraph = new Canvas { Height = 46, ClipToBounds = true, Margin = new Thickness(0, 6, 0, 0) };
        networkDownLine = CreateNetworkLine("AccentBrush", 1);
        networkUpLine = CreateNetworkLine("MutedBrush", .7);
        networkGraph.Children.Add(networkDownLine);
        networkGraph.Children.Add(networkUpLine);
        networkGraph.SizeChanged += (_, _) => DrawNetworkGraph();
        body.Children.Add(networkGraph);

        networkWifi = new TextBlock { FontSize = 12, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 8, 0, 0) };
        networkWifi.SetResourceReference(TextBlock.ForegroundProperty, "TextBrush");
        body.Children.Add(networkWifi);
        networkDetail = new TextBlock { FontSize = 12, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 4, 0, 0) };
        networkDetail.SetResourceReference(TextBlock.ForegroundProperty, "MutedBrush");
        body.Children.Add(networkDetail);
        body.Children.Add(status);
        status.Text = "每秒更新网速；延迟每 5 秒测一次。";
    }

    private static Polyline CreateNetworkLine(string brushKey, double opacity)
    {
        var line = new Polyline { StrokeThickness = 1.5, Opacity = opacity, StrokeLineJoin = PenLineJoin.Round };
        line.SetResourceReference(Shape.StrokeProperty, brushKey);
        return line;
    }

    private async Task RefreshNetworkAsync()
    {
        if (disposed || !widgetActive || networkMonitor is null) return;
        NetworkSnapshot snapshot;
        try { snapshot = networkMonitor.Sample(); }
        catch (Exception) { snapshot = new NetworkSnapshot("网络", "", false, null, null, null, null, 0, 0, null, "无法读取网络状态。"); }
        ApplyNetworkSnapshot(snapshot);
        networkTickCount++;
        if (!networkPinging && (networkTickCount == 1 || networkTickCount % 5 == 0) && !string.IsNullOrWhiteSpace(snapshot.Gateway))
        {
            networkPinging = true;
            _ = PingNetworkAsync(snapshot.Gateway!);
        }
    }

    private async Task PingNetworkAsync(string host)
    {
        try
        {
            var latency = await NetworkMonitor.PingAsync(host);
            if (disposed || !widgetActive) return;
            networkLatencyMs = latency ?? -1;
            UpdateNetworkDetail();
        }
        finally { networkPinging = false; }
    }

    internal void ApplyNetworkSnapshot(NetworkSnapshot snapshot)
    {
        if (networkAdapter is null || networkDown is null || networkUp is null || networkWifi is null) return;
        networkAdapter.Text = snapshot.Connected ? $"{snapshot.AdapterName} · {snapshot.AdapterKind}" : "未连接";
        networkDown.Text = "↓ " + FormatRate(snapshot.DownloadBytesPerSecond);
        networkUp.Text = "↑ " + FormatRate(snapshot.UploadBytesPerSecond);
        LastIPv4 = snapshot.IPv4;
        if (snapshot.LatencyMs is long ms) networkLatencyMs = ms;
        if (snapshot.Ssid is not null)
            networkWifi.Text = $"Wi-Fi：{snapshot.Ssid} · 信号 {snapshot.SignalPercent ?? 0}%";
        else if (snapshot.AdapterKind == "Wi-Fi")
            networkWifi.Text = "Wi-Fi：已连接（未读取到名称）";
        else if (snapshot.Connected)
            networkWifi.Text = "Wi-Fi：未使用（有线连接）";
        else
            networkWifi.Text = "Wi-Fi：未连接";
        networkDownSamples.Add(Math.Max(0, snapshot.DownloadBytesPerSecond));
        networkUpSamples.Add(Math.Max(0, snapshot.UploadBytesPerSecond));
        if (networkDownSamples.Count > NetworkSampleCount) networkDownSamples.RemoveAt(0);
        if (networkUpSamples.Count > NetworkSampleCount) networkUpSamples.RemoveAt(0);
        DrawNetworkGraph();
        UpdateNetworkDetail();
        status.Text = snapshot.Error ?? "每秒更新网速；延迟每 5 秒测一次。";
    }

    private void UpdateNetworkDetail()
    {
        if (networkDetail is null) return;
        var latency = networkLatencyMs >= 0 ? $"{networkLatencyMs} ms" : "—";
        networkDetail.Text = $"IP {LastIPv4 ?? "—"} · 延迟 {latency}";
    }

    internal static string FormatRate(double bytesPerSecond)
    {
        if (bytesPerSecond >= 1024 * 1024) return (bytesPerSecond / (1024 * 1024)).ToString("0.0", CultureInfo.InvariantCulture) + " MB/s";
        if (bytesPerSecond >= 1024) return (bytesPerSecond / 1024).ToString("0", CultureInfo.InvariantCulture) + " KB/s";
        return Math.Max(0, Math.Round(bytesPerSecond)).ToString("0", CultureInfo.InvariantCulture) + " B/s";
    }

    private void DrawNetworkGraph()
    {
        if (networkGraph is null || networkDownLine is null || networkUpLine is null) return;
        var width = networkGraph.ActualWidth;
        var height = networkGraph.ActualHeight;
        if (width <= 1 || height <= 1) return;
        var max = 1024d;
        foreach (var value in networkDownSamples) if (value > max) max = value;
        foreach (var value in networkUpSamples) if (value > max) max = value;
        networkDownLine.Points = BuildPoints(networkDownSamples, width, height, max);
        networkUpLine.Points = BuildPoints(networkUpSamples, width, height, max);
    }

    private static PointCollection BuildPoints(List<double> samples, double width, double height, double max)
    {
        var points = new PointCollection();
        var count = samples.Count;
        if (count == 0) return points;
        for (var i = 0; i < count; i++)
        {
            var x = count == 1 ? width : width - (count - 1 - i) * (width / (NetworkSampleCount - 1));
            var y = height - Math.Clamp(samples[i] / max, 0, 1) * (height - 2) - 1;
            points.Add(new Point(Math.Max(0, x), y));
        }
        return points;
    }
}
