using System;
using System.Collections.Generic;
using System.Linq;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using Secondary.Desktop;

namespace Secondary.App.Presentation;

// Volume mixer widget: master volume plus one row per application audio session,
// each with its own slider and mute toggle (Windows Core Audio, default output device).
public sealed partial class HomeUtilityWidget
{
    // Test seams: production defaults talk to VolumeMixer; tests swap these to fake data.
    internal static Func<AudioSession[]>? SessionSource;
    internal static Action<string, float>? SessionVolumeTarget;
    internal static Action<string, bool>? SessionMuteTarget;
    internal static Func<MasterVolumeLevel?>? MasterSource;
    internal static Action<float>? MasterVolumeTarget;
    internal static Action<bool>? MasterMuteTarget;

    private sealed class VolumeRow
    {
        public required AudioSession Session { get; set; }
        public required Slider Slider { get; init; }
        public required Button Mute { get; init; }
        public required TextBlock Percent { get; init; }
        public required Grid Root { get; init; }
        public bool Muted { get; set; }
    }

    private readonly Dictionary<string, VolumeRow> volumeRows = new(StringComparer.Ordinal);
    private StackPanel? volumeList;
    private TextBlock? volumeEmpty;
    private Slider? masterSlider;
    private Button? masterMuteButton;
    private TextBlock? masterPercent;
    private bool masterMuted, updatingVolumeUi;

    public int VolumeRowCount => volumeRows.Count;

    private void RenderVolumeMixer()
    {
        var master = new Grid { Margin = new Thickness(0, 0, 0, 6) };
        master.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        master.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        master.ColumnDefinitions.Add(new ColumnDefinition());
        master.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        master.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        var masterLabel = new TextBlock { Text = "主音量", FontSize = 12, FontWeight = FontWeights.SemiBold, VerticalAlignment = VerticalAlignment.Center };
        masterLabel.SetResourceReference(TextBlock.ForegroundProperty, "TextBrush");
        master.Children.Add(masterLabel);
        masterPercent = new TextBlock { Text = "—", FontSize = 12, Width = 40, TextAlignment = TextAlignment.Right, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 0, 6, 0) };
        masterPercent.SetResourceReference(TextBlock.ForegroundProperty, "MutedBrush");
        Grid.SetColumn(masterPercent, 1); master.Children.Add(masterPercent);
        masterMuteButton = SmallButton("静音", () => ToggleMasterMute());
        AutomationProperties.SetName(masterMuteButton, "主音量静音");
        Grid.SetColumn(masterMuteButton, 2); master.Children.Add(masterMuteButton);
        masterSlider = CreateVolumeSlider();
        Grid.SetRow(masterSlider, 1); Grid.SetColumnSpan(masterSlider, 3);
        masterSlider.ValueChanged += (_, e) =>
        {
            if (updatingVolumeUi) return;
            var value = (float)(e.NewValue / 100d);
            ApplyMasterVolume(value);
            if (masterPercent is not null) masterPercent.Text = $"{Math.Round(e.NewValue):0}%";
        };
        master.Children.Add(masterSlider);
        body.Children.Add(master);

        volumeList = new StackPanel { Margin = new Thickness(0, 2, 0, 0) };
        body.Children.Add(volumeList);
        volumeEmpty = new TextBlock { Text = "没有正在播放声音的应用。播放音乐或视频后会自动出现。", FontSize = 12, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 14, 0, 0) };
        volumeEmpty.SetResourceReference(TextBlock.ForegroundProperty, "MutedBrush");
        body.Children.Add(volumeEmpty);
        body.Children.Add(status);
        status.Text = "拖动滑块单独调节每个应用的音量；每 2 秒自动刷新。";
        RefreshMasterVolume();
    }

    private static Button SmallButton(string content, Action action)
    {
        var button = new Button { Content = content, MinHeight = 28, Height = 28, MinWidth = 48, Padding = new Thickness(8, 0, 8, 0), FontSize = 11, Margin = new Thickness(0) };
        button.Click += (_, _) => action();
        return button;
    }

    private static Slider CreateVolumeSlider()
    {
        var slider = new Slider { Minimum = 0, Maximum = 100, SmallChange = 1, LargeChange = 10, IsMoveToPointEnabled = true, Height = 26, VerticalAlignment = VerticalAlignment.Center };
        slider.SetResourceReference(FrameworkElement.StyleProperty, "WidgetSlider");
        return slider;
    }

    private void ToggleMasterMute()
    {
        masterMuted = !masterMuted;
        ApplyMasterMute(masterMuted);
        if (masterMuteButton is not null) masterMuteButton.Content = masterMuted ? "已静音" : "静音";
    }

    internal void RefreshVolumeSessions()
    {
        if (disposed || volumeList is null) return;
        AudioSession[] sessions;
        try { sessions = SessionSource?.Invoke() ?? VolumeMixer.GetSessions(); }
        catch (Exception) { sessions = []; }
        SyncVolumeRows(sessions);
        RefreshMasterVolume();
    }

    private static void ApplyMasterVolume(float value) { if (MasterVolumeTarget is { } set) set(value); else VolumeMixer.SetMasterVolume(value); }
    private static void ApplyMasterMute(bool mute) { if (MasterMuteTarget is { } set) set(mute); else VolumeMixer.SetMasterMute(mute); }
    private static void ApplySessionVolume(string id, float value) { if (SessionVolumeTarget is { } set) set(id, value); else VolumeMixer.SetSessionVolume(id, value); }
    private static void ApplySessionMute(string id, bool mute) { if (SessionMuteTarget is { } set) set(id, mute); else VolumeMixer.SetSessionMute(id, mute); }

    private void RefreshMasterVolume()
    {
        if (masterSlider is null || masterPercent is null) return;
        MasterVolumeLevel? master;
        try { master = MasterSource?.Invoke() ?? VolumeMixer.GetMaster(); }
        catch (Exception) { master = null; }
        if (master is null)
        {
            if (!masterSlider.IsMouseOver && !masterSlider.IsKeyboardFocusWithin) masterPercent.Text = "—";
            return;
        }
        masterMuted = master.Muted;
        if (masterMuteButton is not null) masterMuteButton.Content = masterMuted ? "已静音" : "静音";
        var target = Math.Clamp(master.Volume * 100f, 0f, 100f);
        if (!masterSlider.IsMouseOver && !masterSlider.IsKeyboardFocusWithin && Math.Abs(masterSlider.Value - target) >= 1)
        {
            updatingVolumeUi = true;
            try { masterSlider.Value = target; } finally { updatingVolumeUi = false; }
        }
        SetText(masterPercent, $"{Math.Round(target):0}%");
    }

    private static void SetText(TextBlock block, string text)
    {
        if (!string.Equals(block.Text, text, StringComparison.Ordinal)) block.Text = text;
    }

    private void SyncVolumeRows(AudioSession[] sessions)
    {
        if (volumeList is null) return;
        var current = sessions.Select(s => s.Id).ToHashSet(StringComparer.Ordinal);
        foreach (var id in volumeRows.Keys.Where(id => !current.Contains(id)).ToArray())
        {
            volumeList.Children.Remove(volumeRows[id].Root);
            volumeRows.Remove(id);
        }
        foreach (var session in sessions)
        {
            if (volumeRows.TryGetValue(session.Id, out var row))
            {
                row.Session = session;
                if (!row.Slider.IsMouseOver && !row.Slider.IsKeyboardFocusWithin)
                {
                    var target = Math.Clamp(session.Volume * 100f, 0f, 100f);
                    if (Math.Abs(row.Slider.Value - target) >= 1)
                    {
                        updatingVolumeUi = true;
                        try { row.Slider.Value = target; } finally { updatingVolumeUi = false; }
                    }
                    SetText(row.Percent, $"{Math.Round(target):0}%");
                }
                row.Muted = session.Muted;
                var muteLabel = session.Muted ? "已静音" : "静音";
                if (!string.Equals(row.Mute.Content as string, muteLabel, StringComparison.Ordinal)) row.Mute.Content = muteLabel;
                continue;
            }
            var created = CreateVolumeRow(session);
            volumeRows[session.Id] = created;
            volumeList.Children.Add(created.Root);
        }
        if (volumeEmpty is not null) volumeEmpty.Visibility = volumeRows.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private VolumeRow CreateVolumeRow(AudioSession session)
    {
        var grid = new Grid { Margin = new Thickness(0, 6, 0, 2) };
        grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        grid.ColumnDefinitions.Add(new ColumnDefinition());
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        var icon = CreateSessionIcon(session, 18);
        icon.Margin = new Thickness(0, 0, 8, 0); icon.VerticalAlignment = VerticalAlignment.Center;
        grid.Children.Add(icon);
        var name = new TextBlock { Text = session.Name, FontSize = 13, TextTrimming = TextTrimming.CharacterEllipsis, VerticalAlignment = VerticalAlignment.Center };
        name.SetResourceReference(TextBlock.ForegroundProperty, "TextBrush");
        Grid.SetColumn(name, 1); grid.Children.Add(name);
        var percent = new TextBlock { Text = $"{Math.Round(session.Volume * 100f):0}%", FontSize = 12, Width = 36, TextAlignment = TextAlignment.Right, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 0, 6, 0) };
        percent.SetResourceReference(TextBlock.ForegroundProperty, "MutedBrush");
        Grid.SetColumn(percent, 2); grid.Children.Add(percent);
        var mute = SmallButton(session.Muted ? "已静音" : "静音", () => { });
        AutomationProperties.SetName(mute, "静音 " + session.Name);
        Grid.SetColumn(mute, 3); grid.Children.Add(mute);
        var slider = CreateVolumeSlider();
        Grid.SetRow(slider, 1); Grid.SetColumnSpan(slider, 4);
        grid.Children.Add(slider);

        var row = new VolumeRow { Session = session, Slider = slider, Mute = mute, Percent = percent, Root = grid, Muted = session.Muted };
        updatingVolumeUi = true;
        try { slider.Value = Math.Clamp(session.Volume * 100f, 0f, 100f); } finally { updatingVolumeUi = false; }
        slider.ValueChanged += (_, e) =>
        {
            if (updatingVolumeUi) return;
            var value = (float)(e.NewValue / 100d);
            ApplySessionVolume(row.Session.Id, value);
            row.Percent.Text = $"{Math.Round(e.NewValue):0}%";
        };
        mute.Click += (_, _) =>
        {
            row.Muted = !row.Muted;
            mute.Content = row.Muted ? "已静音" : "静音";
            ApplySessionMute(row.Session.Id, row.Muted);
        };
        return row;
    }

    private static FrameworkElement CreateSessionIcon(AudioSession session, double size)
    {
        var icon = ShortcutIcons.ForPath(session.IconPath);
        if (icon is not null)
        {
            var image = new Image { Source = icon, Width = size, Height = size, Stretch = Stretch.Uniform };
            RenderOptions.SetBitmapScalingMode(image, BitmapScalingMode.HighQuality);
            return image;
        }
        return new Border
        {
            Width = size, Height = size, CornerRadius = new CornerRadius(4), Background = ShortcutIcons.FallbackBrush(session.Name),
            Child = new TextBlock
            {
                Text = ShortcutIcons.Initial(session.Name), Foreground = Brushes.White, FontSize = Math.Max(9, size * 0.55),
                HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center
            }
        };
    }
}
