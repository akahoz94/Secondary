using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using Secondary.Core;
using Secondary.Shared;

namespace Secondary.App.Presentation;

// A home-page shortcut box: a small frame where shortcuts can be pinned by dragging files,
// URLs or existing launchpad tiles in, and launched with one click. Tiles show the target's
// real shell icon with the name underneath, laid out as a wrapping grid of icons.
// Entries stay in shortcuts.json; this widget only stores their ids, so edits stay in sync.
public sealed partial class HomeUtilityWidget
{
    private const string ShortcutHintText = "把快捷方式、文件或网址拖进来；点击图标即可运行";
    internal const int MaxPinnedShortcuts = 24;
    private const double TileWidth = 70;
    private const double TileHeight = 92;
    private const double IconSize = 32;
    private const double LabelWidth = 66;
    private WrapPanel? shortcutGrid;
    private TextBlock? shortcutHint;
    private readonly List<(Button Tile, Grid IconHost, TextBlock Name)> shortcutTiles = [];
    private double shortcutScale = 1;
    private double shortcutTileWidth = TileWidth;
    private double shortcutTileHeight = TileHeight;
    private double shortcutIconSize = IconSize;
    private double shortcutLabelWidth = LabelWidth;
    private Point shortcutDragStart;

    private void RenderShortcuts()
    {
        shortcutHint = Label(ShortcutHintText, 11);
        shortcutHint.TextWrapping = TextWrapping.Wrap;
        shortcutHint.SetResourceReference(TextBlock.ForegroundProperty, "MutedBrush");
        body.Children.Add(shortcutHint);
        shortcutGrid = new WrapPanel { Margin = new Thickness(0, 8, 0, 0), Orientation = Orientation.Horizontal };
        body.Children.Add(shortcutGrid);
        var actions = new WrapPanel { Margin = new Thickness(0, 4, 0, 0) };
        var add = ActionButton("＋ 添加快捷方式", () => AddShortcut?.Invoke());
        add.FontSize = 12; add.MinHeight = 30; add.Height = 30; add.Padding = new Thickness(10, 0, 10, 0);
        actions.Children.Add(add);
        var addWebsite = ActionButton("＋ 添加网址", () => AddWebsiteShortcut?.Invoke());
        addWebsite.FontSize = 12; addWebsite.MinHeight = 30; addWebsite.Height = 30; addWebsite.Padding = new Thickness(10, 0, 10, 0);
        addWebsite.ToolTip = "做一个网页快开：输入网址即可添加";
        actions.Children.Add(addWebsite);
        var openLaunchpad = ActionButton("管理全部快捷方式", () => LaunchShortcutById?.Invoke(this, ManageShortcutsCommand));
        openLaunchpad.FontSize = 12; openLaunchpad.MinHeight = 30; openLaunchpad.Height = 30; openLaunchpad.Padding = new Thickness(10, 0, 10, 0);
        actions.Children.Add(openLaunchpad);
        body.Children.Add(actions);
        // A Border with no Background is not hit-testable, so drops over empty space never
        // reached this widget. Transparent keeps the visuals while accepting drops everywhere.
        Background = Brushes.Transparent;
        AllowDrop = true;
        PreviewDragOver += HandleShortcutDragOver;
        PreviewDrop += HandleShortcutDrop;
        // The frame's drag strip sits above this content; let drops on the whole widget,
        // including the title strip, reach the shortcut importer.
        Loaded += OnShortcutWidgetLoaded;
        Unloaded += OnShortcutWidgetUnloaded;
        RefreshShortcuts();
    }

    private HomeWidget? shortcutFrame;
    private void OnShortcutWidgetLoaded(object sender, RoutedEventArgs e)
    {
        if (shortcutFrame is not null || Parent is not HomeWidget frame) return;
        shortcutFrame = frame;
        frame.AllowDrop = true;
        frame.PreviewDragOver += HandleShortcutDragOver;
        frame.PreviewDrop += HandleShortcutDrop;
    }
    private void OnShortcutWidgetUnloaded(object sender, RoutedEventArgs e)
    {
        if (shortcutFrame is null) return;
        shortcutFrame.PreviewDragOver -= HandleShortcutDragOver;
        shortcutFrame.PreviewDrop -= HandleShortcutDrop;
        shortcutFrame = null;
    }
    private static bool HasShortcutDragData(DragEventArgs e, out bool web)
    {
        var files = e.Data.GetDataPresent(DataFormats.FileDrop);
        web = !files && Uri.TryCreate(e.Data.GetData(DataFormats.UnicodeText) as string, UriKind.Absolute, out var uri) && uri.Scheme is "http" or "https";
        return e.Data.GetDataPresent("Secondary.ShortcutId") || files || web;
    }
    private void HandleShortcutDragOver(object sender, DragEventArgs e)
    {
        e.Effects = HasShortcutDragData(e, out _) ? DragDropEffects.Copy : DragDropEffects.None;
        e.Handled = true;
    }
    private void HandleShortcutDrop(object sender, DragEventArgs e)
    {
        e.Handled = true;
        if (e.Data.GetData("Secondary.ShortcutId") is string id)
        {
            var target = FindShortcutTile(e.OriginalSource as DependencyObject);
            if (target is not null && target.Tag is string beforeId) ReorderPinned(id, beforeId);
            else PinShortcut(id);
            return;
        }
        if (e.Data.GetData(DataFormats.FileDrop) is string[] files) { ImportShortcutFiles(files); return; }
        if (e.Data.GetData(DataFormats.UnicodeText) is string text) ImportShortcutUrl(text);
    }

    public void ReloadShortcuts() { if (Settings.Kind == "Shortcuts") RefreshShortcuts(); }
    public string[] PinnedShortcutIds => Settings.ShortcutIds ?? [];
    public void PinShortcut(string id, bool remove = false) => Pin(id, remove);
    public void ImportShortcutFiles(string[] files) => Import(files);
    public void ImportShortcutUrl(string value)
    {
        if (!Uri.TryCreate(value, UriKind.Absolute, out var uri) || uri.Scheme is not ("http" or "https")) return;
        ImportEntries([new ShortcutEntry(Guid.NewGuid().ToString("N"), uri.Host, "日常", Steps: [new ShortcutStep("Open", uri.AbsoluteUri)])]);
    }
    private ShortcutLibrary OpenLibrary() => new(ShortcutsFilePath?.Invoke(this)
        ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Secondary", "shortcuts.json"));

    private void RefreshShortcuts()
    {
        if (shortcutGrid is null) return;
        shortcutGrid.Children.Clear();
        shortcutTiles.Clear();
        var library = OpenLibrary();
        var all = library.Load();
        var ids = (Settings.ShortcutIds ?? []).Where(id => all.Any(e => e.Id == id)).Take(MaxPinnedShortcuts).ToArray();
        if (ids.Length == 0)
        {
            var empty = new TextBlock { Text = "（还没有固定的快捷方式）", FontSize = 12, TextWrapping = TextWrapping.Wrap };
            empty.SetResourceReference(TextBlock.ForegroundProperty, "MutedBrush");
            shortcutGrid.Children.Add(empty);
            return;
        }
        foreach (var id in ids)
        {
            var entry = all.First(e => e.Id == id);
            shortcutGrid.Children.Add(CreateShortcutTile(entry));
        }
        UpdateShortcutLayout(shortcutScale);
    }

    // One launcher tile: the target's real icon above a one-or-two-line name. Websites have no
    // icon on disk, so they get a coloured initial badge instead of a blank square.
    private FrameworkElement CreateShortcutTile(ShortcutEntry entry)
    {
        var iconHost = new Grid { Height = shortcutIconSize, HorizontalAlignment = HorizontalAlignment.Center };
        iconHost.Children.Add(ShortcutIcons.Visual(entry, shortcutIconSize));
        var name = new TextBlock
        {
            Text = entry.Name, FontSize = Math.Clamp(10 * shortcutScale, 9, 12), TextAlignment = TextAlignment.Center,
            Margin = new Thickness(0, 6, 0, 0), TextWrapping = TextWrapping.Wrap,
            TextTrimming = TextTrimming.CharacterEllipsis, MaxHeight = 28, Width = shortcutLabelWidth
        };
        var stack = new StackPanel { Width = shortcutLabelWidth };
        stack.Children.Add(iconHost);
        stack.Children.Add(name);
        var tile = new Button
        {
            Content = stack, Width = shortcutTileWidth, Height = shortcutTileHeight, MinWidth = 0, MinHeight = 0,
            Padding = new Thickness(0, 10, 0, 6), Margin = new Thickness(1, 0, 1, 4), Tag = entry.Id,
            ToolTip = string.Join("\n", entry.Steps!.Select(s => $"{s.Kind}: {s.Target}"))
        };
        System.Windows.Automation.AutomationProperties.SetName(tile, entry.Name);
        System.Windows.Automation.AutomationProperties.SetHelpText(tile, ShortcutIcons.IsWebsite(entry.Steps![0].Target) ? "网站" : entry.Steps![0].Target);
        tile.Click += (_, _) => LaunchShortcutById?.Invoke(this, entry.Id);
        tile.PreviewMouseLeftButtonDown += (_, e) => shortcutDragStart = e.GetPosition(tile);
        tile.PreviewMouseMove += (_, e) =>
        {
            if (e.LeftButton == MouseButtonState.Pressed && (e.GetPosition(tile) - shortcutDragStart).Length > 8)
                DragDrop.DoDragDrop(tile, new DataObject("Secondary.ShortcutId", entry.Id), DragDropEffects.Move);
        };
        var menu = new ContextMenu();
        foreach (var (label, action) in new (string, Action)[]
        {
            ("编辑", () => EditShortcutById?.Invoke(this, entry.Id)),
            ("上移", () => MovePinned(entry.Id, -1)),
            ("下移", () => MovePinned(entry.Id, 1)),
            ("从此组件移除", () => Pin(entry.Id, remove: true))
        })
        {
            var item = new MenuItem { Header = label };
            item.Click += (_, _) => action();
            menu.Items.Add(item);
        }
        tile.ContextMenu = menu;
        shortcutTiles.Add((tile, iconHost, name));
        return tile;
    }

    internal void UpdateShortcutLayout(double scale)
    {
        if (shortcutGrid is null) return;
        shortcutScale = scale;
        if (shortcutTiles.Count == 0) return;
        shortcutTileWidth = Math.Clamp(Math.Round(TileWidth * scale), 56, 78);
        shortcutTileHeight = Math.Clamp(Math.Round(TileHeight * scale), 76, 98);
        shortcutIconSize = Math.Clamp(Math.Round(IconSize * scale), 26, 38);
        shortcutLabelWidth = Math.Max(48, shortcutTileWidth - 4);
        var nameSize = Math.Clamp(10 * scale, 9, 12);
        foreach (var (tile, iconHost, name) in shortcutTiles)
        {
            tile.Width = shortcutTileWidth;
            tile.Height = shortcutTileHeight;
            iconHost.Height = shortcutIconSize;
            if (iconHost.Children.OfType<FrameworkElement>().FirstOrDefault() is { } visual)
            {
                visual.Width = shortcutIconSize;
                visual.Height = shortcutIconSize;
                if (visual is Border { Child: TextBlock badge }) badge.FontSize = Math.Max(11, shortcutIconSize * 0.5);
            }
            name.Width = shortcutLabelWidth;
            name.FontSize = nameSize;
            if (tile.Content is StackPanel stack) stack.Width = shortcutLabelWidth;
        }
    }

    private static Button? FindShortcutTile(DependencyObject? node)
    {
        while (node is not null)
        {
            if (node is Button { Tag: string } button) return button;
            node = VisualTreeHelper.GetParent(node);
        }
        return null;
    }

    private void CommitPinned(string[] next)
    {
        if (SaveRequested?.Invoke(Settings with { ShortcutIds = next }) != true)
        {
            if (shortcutHint is not null) shortcutHint.Text = "固定失败；请检查首页设置能否保存。";
            return;
        }
        Settings = Settings with { ShortcutIds = next };
        if (shortcutHint is not null) shortcutHint.Text = ShortcutHintText;
        RefreshShortcuts();
        NotifyShortcutLibraryChanged();
    }

    private void Pin(string id, bool remove = false)
    {
        if (!remove && !OpenLibrary().Load().Any(e => e.Id == id))
        { if (shortcutHint is not null) shortcutHint.Text = "这个快捷方式已不存在。"; return; }
        var current = Settings.ShortcutIds ?? [];
        var next = remove ? current.Where(x => x != id).ToArray() : current.Append(id).Distinct().ToArray();
        if (next.Length > MaxPinnedShortcuts)
        {
            if (shortcutHint is not null) shortcutHint.Text = $"首页组件最多固定 {MaxPinnedShortcuts} 个；请先移除一个再固定。";
            return;
        }
        CommitPinned(next);
    }

    private void MovePinned(string id, int delta)
    {
        var current = Settings.ShortcutIds ?? [];
        var index = Array.IndexOf(current, id);
        var target = index + delta;
        if (index < 0 || target < 0 || target >= current.Length) return;
        var next = current.ToArray();
        (next[index], next[target]) = (next[target], next[index]);
        CommitPinned(next);
    }

    private void ReorderPinned(string id, string beforeId)
    {
        var current = (Settings.ShortcutIds ?? []).Where(x => x != id).ToArray();
        var index = Array.IndexOf(current, beforeId);
        if (index < 0) return;
        var next = current.Take(index).Append(id).Concat(current.Skip(index)).Take(MaxPinnedShortcuts).ToArray();
        CommitPinned(next);
    }

    private void Import(string[] files)
    {
        var candidates = new List<ShortcutEntry>();
        foreach (var path in files.Take(20))
            try { candidates.Add(ShortcutImport.FromPath(path, "日常")); } catch (Exception) { }
        ImportEntries(candidates.ToArray());
    }

    private void ImportEntries(ShortcutEntry[] entries)
    {
        if (entries.Length == 0) { if (shortcutHint is not null) shortcutHint.Text = "无法从拖入的内容创建快捷方式。"; return; }
        var library = OpenLibrary();
        var all = library.Load();
        if (library.ReadOnly) { if (shortcutHint is not null) shortcutHint.Text = library.Error ?? "快捷方式数据无法写入。"; return; }
        var added = new List<string>();
        foreach (var entry in entries)
        {
            if (all.Length + added.Count >= 200) break;
            var valid = entry with { Id = Guid.NewGuid().ToString("N") };
            all = all.Append(valid).ToArray();
            added.Add(valid.Id);
        }
        if (!library.Save(all)) { if (shortcutHint is not null) shortcutHint.Text = library.Error ?? "保存失败。"; return; }
        var pinned = Settings.ShortcutIds ?? [];
        var slots = Math.Max(0, MaxPinnedShortcuts - pinned.Length);
        var ids = pinned.Concat(added.Take(slots)).Distinct().Take(MaxPinnedShortcuts).ToArray();
        CommitPinned(ids);
        if (shortcutHint is not null && added.Count > slots)
            shortcutHint.Text = $"已添加 {added.Count} 个快捷方式；首页组件最多固定 {MaxPinnedShortcuts} 个，其余可在「快捷导航」中使用。";
    }
}
