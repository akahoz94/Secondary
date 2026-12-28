using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using Windows.Devices.Bluetooth;
using Windows.Devices.Bluetooth.GenericAttributeProfile;
using Windows.Devices.Enumeration;
using Windows.Storage.Streams;

namespace Secondary.App.Presentation;

// Bluetooth battery widget: reads the standard GATT Battery Service (0x180F / 0x2A19)
// from connected, paired Bluetooth LE devices (headsets, mice, keyboards, controllers).
// Enumeration and GATT reads are slow and may fail per device, so they run off the UI
// thread with per-call timeouts and a cached result shown between refreshes.
public sealed partial class HomeUtilityWidget
{
    public sealed record BluetoothBatteryInfo(string Name, int Percent);
    private static readonly Guid BatteryServiceUuid = Guid.Parse("0000180f-0000-1000-8000-00805f9b34fb");
    private static readonly Guid BatteryLevelUuid = Guid.Parse("00002a19-0000-1000-8000-00805f9b34fb");
    private static readonly Brush LowBatteryBrush = new SolidColorBrush(Color.FromRgb(224, 108, 117));
    private StackPanel? bluetoothList;
    private TextBlock? bluetoothMeta;
    private CancellationTokenSource? bluetoothRequest;
    private bool bluetoothBusy;

    public string BluetoothMetaText => bluetoothMeta?.Text ?? "";

    private void RenderBluetooth()
    {
        var header = new DockPanel { Margin = new Thickness(0, 0, 0, 2) };
        var refresh = ActionButton("刷新", () => _ = RefreshBluetoothAsync());
        refresh.MinHeight = 30; refresh.Height = 30; refresh.Padding = new Thickness(10, 0, 10, 0); refresh.FontSize = 12; refresh.Margin = new Thickness(0);
        System.Windows.Automation.AutomationProperties.SetName(refresh, "刷新蓝牙电量");
        DockPanel.SetDock(refresh, Dock.Right); header.Children.Add(refresh);
        var heading = new TextBlock { Text = "蓝牙设备电量", FontSize = 13, VerticalAlignment = VerticalAlignment.Center };
        heading.SetResourceReference(TextBlock.ForegroundProperty, "MutedBrush");
        header.Children.Add(heading);
        body.Children.Add(header);
        bluetoothList = new StackPanel { Margin = new Thickness(0, 4, 0, 0) };
        body.Children.Add(bluetoothList);
        bluetoothMeta = new TextBlock { FontSize = 11, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 6, 0, 0) };
        bluetoothMeta.SetResourceReference(TextBlock.ForegroundProperty, "MutedBrush");
        body.Children.Add(bluetoothMeta);
        body.Children.Add(status);
        status.Text = "读取中…";
    }

    private void PauseBluetoothRequests()
    {
        var request = bluetoothRequest; bluetoothRequest = null; bluetoothBusy = false;
        request?.Cancel();
    }

    private async Task RefreshBluetoothAsync()
    {
        if (disposed || !widgetActive || bluetoothBusy) return;
        bluetoothBusy = true;
        var request = bluetoothRequest = new CancellationTokenSource();
        try
        {
            var readings = await Task.Run(() => ReadBluetoothBatteriesAsync(request.Token), request.Token)
                .WaitAsync(TimeSpan.FromSeconds(20), request.Token);
            if (disposed || request.IsCancellationRequested) return;
            ApplyBluetoothReadings(readings, null);
        }
        catch (OperationCanceledException) { }
        catch (Exception)
        {
            if (!disposed && !request.IsCancellationRequested)
                ApplyBluetoothReadings([], "读取蓝牙设备失败；请确认蓝牙已开启并已配对设备。");
        }
        finally
        {
            if (bluetoothRequest == request) { bluetoothRequest = null; bluetoothBusy = false; }
            request.Dispose();
        }
    }

    private static async Task<List<BluetoothBatteryInfo>> ReadBluetoothBatteriesAsync(CancellationToken token)
    {
        var results = new List<BluetoothBatteryInfo>();
        var devices = await DeviceInformation.FindAllAsync(BluetoothLEDevice.GetDeviceSelector())
            .AsTask(token).WaitAsync(TimeSpan.FromSeconds(5), token);
        foreach (var info in devices)
        {
            token.ThrowIfCancellationRequested();
            BluetoothLEDevice? device = null;
            try
            {
                device = await BluetoothLEDevice.FromIdAsync(info.Id).AsTask(token).WaitAsync(TimeSpan.FromSeconds(4), token);
                if (device is null || device.ConnectionStatus != BluetoothConnectionStatus.Connected) continue;
                var services = await device.GetGattServicesForUuidAsync(BatteryServiceUuid, BluetoothCacheMode.Uncached)
                    .AsTask(token).WaitAsync(TimeSpan.FromSeconds(4), token);
                if (services.Status != GattCommunicationStatus.Success) continue;
                foreach (var service in services.Services)
                {
                    var characteristics = await service.GetCharacteristicsForUuidAsync(BatteryLevelUuid, BluetoothCacheMode.Uncached)
                        .AsTask(token).WaitAsync(TimeSpan.FromSeconds(4), token);
                    if (characteristics.Status != GattCommunicationStatus.Success || characteristics.Characteristics.Count == 0) continue;
                    var read = await characteristics.Characteristics[0].ReadValueAsync(BluetoothCacheMode.Uncached)
                        .AsTask(token).WaitAsync(TimeSpan.FromSeconds(4), token);
                    if (read.Status != GattCommunicationStatus.Success || read.Value.Length == 0) continue;
                    using var reader = DataReader.FromBuffer(read.Value);
                    var level = reader.ReadByte();
                    if (level > 100) continue;
                    var name = string.IsNullOrWhiteSpace(info.Name) ? device.Name : info.Name;
                    results.Add(new BluetoothBatteryInfo(string.IsNullOrWhiteSpace(name) ? "蓝牙设备" : name, level));
                    break;
                }
            }
            catch (OperationCanceledException) when (token.IsCancellationRequested) { throw; }
            catch (Exception) { }
            finally { device?.Dispose(); }
        }
        return results.OrderBy(r => r.Name, StringComparer.CurrentCultureIgnoreCase).ToList();
    }

    // Separated so the UI can be verified without real Bluetooth hardware.
    internal void ApplyBluetoothReadings(IReadOnlyList<BluetoothBatteryInfo> readings, string? error)
    {
        if (bluetoothList is null || bluetoothMeta is null) return;
        bluetoothList.Children.Clear();
        if (error is not null) { bluetoothMeta.Text = error; status.Text = ""; return; }
        if (readings.Count == 0)
        {
            bluetoothMeta.Text = "未发现已连接的蓝牙设备。请先配对并连接耳机、鼠标或键盘，再点「刷新」。";
            status.Text = "仅显示支持电量服务的蓝牙设备。";
            return;
        }
        foreach (var reading in readings) bluetoothList.Children.Add(CreateBluetoothRow(reading));
        bluetoothMeta.Text = $"已连接 {readings.Count} 台 · {DateTime.Now:HH:mm} 更新";
        status.Text = readings.Any(r => r.Percent < 20) ? "有设备电量低于 20%，记得充电。" : "";
    }

    private static FrameworkElement CreateBluetoothRow(BluetoothBatteryInfo reading)
    {
        var percent = Math.Clamp(reading.Percent, 0, 100);
        var grid = new Grid { Margin = new Thickness(0, 6, 0, 2) };
        grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        grid.ColumnDefinitions.Add(new ColumnDefinition());
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        var name = new TextBlock { Text = reading.Name, FontSize = 13, TextTrimming = TextTrimming.CharacterEllipsis, VerticalAlignment = VerticalAlignment.Center };
        name.SetResourceReference(TextBlock.ForegroundProperty, "TextBrush");
        grid.Children.Add(name);
        var label = new TextBlock { Text = $"{percent}%", FontSize = 13, FontWeight = FontWeights.SemiBold, Margin = new Thickness(8, 0, 0, 0), VerticalAlignment = VerticalAlignment.Center };
        if (percent < 20) label.Foreground = LowBatteryBrush; else label.SetResourceReference(TextBlock.ForegroundProperty, "AccentBrush");
        Grid.SetColumn(label, 1);
        grid.Children.Add(label);
        var bar = new Grid { Height = 5, Margin = new Thickness(0, 5, 0, 0) };
        bar.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(Math.Max(1, percent), GridUnitType.Star) });
        bar.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(Math.Max(1, 100 - percent), GridUnitType.Star) });
        var fill = new Border { CornerRadius = new CornerRadius(3) };
        if (percent < 20) fill.Background = LowBatteryBrush; else fill.SetResourceReference(Border.BackgroundProperty, "AccentBrush");
        bar.Children.Add(fill);
        Grid.SetRow(bar, 1); Grid.SetColumnSpan(bar, 2);
        grid.Children.Add(bar);
        System.Windows.Automation.AutomationProperties.SetName(grid, $"{reading.Name} 电量 {percent}%");
        return grid;
    }
}
