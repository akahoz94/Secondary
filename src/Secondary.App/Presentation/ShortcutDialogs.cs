using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using Microsoft.Win32;
using Secondary.Core;

namespace Secondary.App.Presentation;

public static class ShortcutDialogs
{
    // Existing group names offered as quick picks in the editor (wired by MainWindow).
    public static Func<string[]>? KnownGroups { get; set; }
    public static Button Button(string text, Action click)
    { var button = new Button { Content = text, Margin = new Thickness(0,0,8,8) }; button.Click += (_, _) => click(); return button; }
    public static TextBox Field(Panel panel, string label, string value, int max = 4096)
    {
        var caption = new TextBlock { Text = label, FontSize = 13, Margin = new Thickness(0,10,0,5) }; caption.SetResourceReference(TextBlock.ForegroundProperty,"MutedBrush"); panel.Children.Add(caption);
        var input = new TextBox { Text = value, MaxLength = max, MinHeight = 40 }; System.Windows.Automation.AutomationProperties.SetName(input,label); panel.Children.Add(input); return input;
    }
    private static bool Show(Window owner, string title, FrameworkElement content, string accept, Func<bool> validate, TextBlock? validation = null)
    {
        var dialog = new Window { Owner = owner, Title = title, Width = Math.Max(360,Math.Min(800,owner.ActualWidth-40)), Height = Math.Max(320,Math.Min(840,owner.ActualHeight-40)), WindowStartupLocation = WindowStartupLocation.CenterOwner, ShowInTaskbar = false, ResizeMode = ResizeMode.CanResize, MinWidth = 360, MinHeight = 320, FontFamily = owner.FontFamily, FontSize = 14, Resources = owner.Resources };
        dialog.SetResourceReference(Window.BackgroundProperty,"SheetBrush"); dialog.SetResourceReference(Window.ForegroundProperty,"TextBrush");
        var grid = new Grid { Margin = new Thickness(24) }; grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto }); grid.RowDefinitions.Add(new RowDefinition()); grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        var header = new StackPanel { Margin = new Thickness(0,0,0,20) };
        header.Children.Add(new TextBlock { Text = title, FontSize = 26, FontWeight = FontWeights.SemiBold });
        var subtitle = new TextBlock { Text = validation is null ? "检查操作内容后再继续" : "自定义入口与执行步骤 · 保存不会启动任何操作", FontSize = 12, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0,6,0,0) }; subtitle.SetResourceReference(TextBlock.ForegroundProperty,"MutedBrush"); header.Children.Add(subtitle); grid.Children.Add(header);
        var scroll = new ScrollViewer { Content = content, VerticalScrollBarVisibility = ScrollBarVisibility.Auto, HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled, Margin = new Thickness(0,0,0,16) }; Grid.SetRow(scroll,1); grid.Children.Add(scroll);
        var actions = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
        var cancel = Button("取消",() => dialog.DialogResult = false); cancel.IsCancel = true; actions.Children.Add(cancel);
        var ok = Button(accept,() => { if (validate()) dialog.DialogResult = true; }); ok.IsDefault = true; ok.SetResourceReference(Control.BackgroundProperty,"SelectedBrush"); actions.Children.Add(ok);
        var footer = new StackPanel(); if (validation is not null) footer.Children.Add(validation); footer.Children.Add(actions); Grid.SetRow(footer,2); grid.Children.Add(footer);
        dialog.Content = grid; return dialog.ShowDialog() == true;
    }
    public static bool Confirm(Window owner, string title, string details, string accept = "确认") => Show(owner,title,new TextBlock { Text = details, TextWrapping = TextWrapping.Wrap, FontSize = 15 },accept,() => true);
    public static ShortcutEntry? Edit(Window owner, ShortcutEntry entry) => Edit(owner, entry, null, false, false)?.Entry;
    // In connection mode a shortcut is stored and run either here or on the main computer (mainName). A new one can
    // choose; an existing one shows where it is.
    public static (ShortcutEntry Entry, bool Main)? Edit(Window owner, ShortcutEntry entry, string? mainName, bool main, bool canChoose)
    {
        var panel = new StackPanel();
        var basic = new StackPanel();
        if (mainName is not null) basic.Children.Add(Placement(mainName, main, canChoose, value => main = value));
        basic.Children.Add(new TextBlock { Text = "基本数据", FontSize = 16, FontWeight = FontWeights.SemiBold });
        var name = Field(basic,"名称",entry.Name,80);
        var metadata = new WrapPanel(); var groupPanel = new StackPanel { Width = 200, Margin = new Thickness(0,0,16,0) }; var iconPanel = new StackPanel { Width = 120 };
        var group = Field(groupPanel,"分组",entry.Group,40);
        var known = KnownGroups?.Invoke() ?? [];
        if (known.Length > 0)
        {
            var picks = new ComboBox { Margin = new Thickness(0, 6, 0, 0), MinHeight = 34, ToolTip = "选择已有分组" };
            foreach (var groupName in known) picks.Items.Add(groupName);
            picks.SelectionChanged += (_, _) => { if (picks.SelectedItem is string chosen) group.Text = chosen; };
            groupPanel.Children.Add(picks);
        }
        var icon = Field(iconPanel,"图标／符号",entry.Icon,8); metadata.Children.Add(groupPanel); metadata.Children.Add(iconPanel); basic.Children.Add(metadata);
        panel.Children.Add(Surface(basic));
        var stepHeading = new TextBlock { Text = "执行步骤", FontSize = 16, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0,22,0,6) }; panel.Children.Add(stepHeading);
        var help = new TextBlock { Text = "由上往下依次执行；简单快捷方式只需一个「打开」步骤。", FontSize = 12, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0,0,0,14) }; help.SetResourceReference(TextBlock.ForegroundProperty,"MutedBrush"); panel.Children.Add(help);
        var stepsPanel = new StackPanel(); var steps = new List<StepEditor>();
        var error = new TextBlock { TextWrapping = TextWrapping.Wrap, Visibility = Visibility.Collapsed, Margin = new Thickness(0,0,0,12) }; error.SetResourceReference(TextBlock.ForegroundProperty,"AccentBrush");
        void Render()
        {
            stepsPanel.Children.Clear();
            stepHeading.Text = $"执行步骤  ·  {steps.Count} / 20";
            foreach (var step in steps)
            {
                var wrapper = new StackPanel();
                var controls = new WrapPanel(); controls.Children.Add(new TextBlock { Text = $"{steps.IndexOf(step)+1:00}   {step.Caption}", FontWeight = FontWeights.SemiBold, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0,0,16,8) });
                controls.Children.Add(Button("↑",() => { var i = steps.IndexOf(step); if (i > 0) { steps.RemoveAt(i); steps.Insert(i-1,step); Render(); } }));
                controls.Children.Add(Button("↓",() => { var i = steps.IndexOf(step); if (i < steps.Count-1) { steps.RemoveAt(i); steps.Insert(i+1,step); Render(); } }));
                controls.Children.Add(Button("移除此步",() => { steps.Remove(step); Render(); })); wrapper.Children.Add(controls);
                var buttons = controls.Children.OfType<Button>().ToArray();
                foreach (var button in buttons) { button.MinHeight = 32; button.Height = 32; button.Padding = new Thickness(10,4,10,4); button.FontSize = 12; }
                buttons[0].IsEnabled = steps.IndexOf(step) > 0; buttons[1].IsEnabled = steps.IndexOf(step) < steps.Count-1;
                if (step.Parent is Panel old) old.Children.Remove(step);
                wrapper.Children.Add(step); stepsPanel.Children.Add(Surface(wrapper));
            }
        }
        foreach (var step in entry.Steps ?? [new ShortcutStep()]) steps.Add(new StepEditor(step,owner));
        var add = new WrapPanel();
        foreach (var (kind,title) in new[] { ("Open","＋ 打开"),("Wait","＋ 等待"),("Keys","＋ 按键"),("Script","＋ 脚本") })
            add.Children.Add(Button(title,() => { if (steps.Count == 20) { error.Text = "最多 20 个步骤。"; error.Visibility = Visibility.Visible; return; } steps.Add(new StepEditor(new ShortcutStep(kind),owner)); Render(); }));
        panel.Children.Add(stepsPanel); panel.Children.Add(add); Render();
        (ShortcutEntry, bool)? result = null;
        Show(owner,"编辑快捷方式",panel,"保存",() =>
        {
            var candidate = entry with { Name = name.Text.Trim(), Group = string.IsNullOrWhiteSpace(group.Text) ? "未分组" : group.Text.Trim(), Icon = icon.Text, Steps = steps.Select(s => s.Value).ToArray() };
            var problem = ShortcutPolicy.Validate(candidate); if (problem is not null) { error.Text = problem; error.Visibility = Visibility.Visible; return false; }
            result = (candidate, main); return true;
        },error);
        return result;
    }
    // Web quick open: a short dialog that only needs an address. The name falls back to the host
    // and a missing https:// is added, so typing "bilibili.com" is enough.
    public static (ShortcutEntry Entry, bool Main)? AddWebsite(Window owner, string defaultGroup, string? mainName = null, bool main = false, bool canChoose = false)
    {
        var panel = new StackPanel();
        if (mainName is not null) panel.Children.Add(Placement(mainName, main, canChoose, value => main = value));
        var basic = new StackPanel();
        basic.Children.Add(new TextBlock { Text = "网页快开", FontSize = 16, FontWeight = FontWeights.SemiBold });
        var hint = new TextBlock { Text = "只接受 http／https 网址；没写 https:// 会自动补上。保存不会打开网页。", FontSize = 12, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 6, 0, 0) };
        hint.SetResourceReference(TextBlock.ForegroundProperty, "MutedBrush"); basic.Children.Add(hint);
        var name = Field(basic, "名称 · 可留空，默认使用网站域名", "", 80);
        var url = Field(basic, "网址 · 例如 bilibili.com 或 https://example.com", "", 2048);
        var metadata = new WrapPanel();
        var groupPanel = new StackPanel { Width = 200, Margin = new Thickness(0, 0, 16, 0) };
        var iconPanel = new StackPanel { Width = 160 };
        var group = Field(groupPanel, "分组", defaultGroup, 40);
        var known = KnownGroups?.Invoke() ?? [];
        if (known.Length > 0)
        {
            var picks = new ComboBox { Margin = new Thickness(0, 6, 0, 0), MinHeight = 34, ToolTip = "选择已有分组" };
            foreach (var groupName in known) picks.Items.Add(groupName);
            picks.SelectionChanged += (_, _) => { if (picks.SelectedItem is string chosen) group.Text = chosen; };
            groupPanel.Children.Add(picks);
        }
        var icon = Field(iconPanel, "图标／符号 · 可留空", "", 8);
        metadata.Children.Add(groupPanel); metadata.Children.Add(iconPanel); basic.Children.Add(metadata);
        panel.Children.Add(Surface(basic));
        var error = new TextBlock { TextWrapping = TextWrapping.Wrap, Visibility = Visibility.Collapsed, Margin = new Thickness(0, 0, 0, 12) };
        error.SetResourceReference(TextBlock.ForegroundProperty, "AccentBrush");
        (ShortcutEntry, bool)? result = null;
        Show(owner, "添加网址", panel, "添加", () =>
        {
            if (!WebsiteShortcut.TryNormalize(url.Text, out var normalized, out var problem)) { error.Text = problem; error.Visibility = Visibility.Visible; return false; }
            ShortcutEntry candidate;
            try { candidate = WebsiteShortcut.Create(name.Text, normalized, string.IsNullOrWhiteSpace(group.Text) ? defaultGroup : group.Text, icon.Text); }
            catch (ArgumentException e) { error.Text = e.Message; error.Visibility = Visibility.Visible; return false; }
            result = (candidate, main); return true;
        }, error);
        return result;
    }
    private static StackPanel Placement(string mainName, bool main, bool canChoose, Action<bool> changed)
    {
        var panel = new StackPanel { Margin = new Thickness(0,0,0,18) };
        panel.Children.Add(new TextBlock { Text = "保存与执行位置", FontSize = 16, FontWeight = FontWeights.SemiBold });
        var hint = new TextBlock { FontSize = 12, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0,6,0,0) }; hint.SetResourceReference(TextBlock.ForegroundProperty,"MutedBrush");
        void Describe(bool onMain) => hint.Text = onMain
            ? "存在主机上并在主机执行；路径请填主机上的位置。第一次执行或内容变更后，需要在主机上确认。"
            : "存在这台设备并在这台设备执行。";
        if (canChoose)
        {
            var choices = new WrapPanel { Margin = new Thickness(0,8,0,0) };
            var local = new RadioButton { Content = "本机", IsChecked = !main, GroupName = "ShortcutPlacement", Margin = new Thickness(0,0,20,0), MinHeight = 32, VerticalContentAlignment = VerticalAlignment.Center };
            var remote = new RadioButton { Content = "主机「" + mainName + "」", IsChecked = main, GroupName = "ShortcutPlacement", MinHeight = 32, VerticalContentAlignment = VerticalAlignment.Center };
            local.SetResourceReference(Control.ForegroundProperty,"TextBrush"); remote.SetResourceReference(Control.ForegroundProperty,"TextBrush");
            local.Checked += (_, _) => { changed(false); Describe(false); };
            remote.Checked += (_, _) => { changed(true); Describe(true); };
            choices.Children.Add(local); choices.Children.Add(remote); panel.Children.Add(choices);
        }
        else panel.Children.Add(new TextBlock { Text = main ? "主机「" + mainName + "」" : "本机", FontSize = 14, Margin = new Thickness(0,8,0,0) });
        Describe(main); panel.Children.Add(hint);
        return panel;
    }
    private static Border Surface(UIElement child)
    {
        var border = new Border { Child = child, Padding = new Thickness(16), CornerRadius = new CornerRadius(14), BorderThickness = new Thickness(1), Margin = new Thickness(0,0,0,12) };
        border.SetResourceReference(Border.BackgroundProperty,"InsetBrush"); border.SetResourceReference(Border.BorderBrushProperty,"LineBrush"); return border;
    }
    // Pick a real program listed in the Windows Start Menu instead of typing its .lnk path by hand.
    private static string? PickStartMenuProgram(Window owner)
    {
        var roots = new[] { Environment.GetFolderPath(Environment.SpecialFolder.CommonPrograms), Environment.GetFolderPath(Environment.SpecialFolder.Programs) }
            .Where(root => !string.IsNullOrWhiteSpace(root) && Directory.Exists(root)).ToArray();
        var programs = new List<(string Name, string Path)>();
        foreach (var root in roots)
            try
            {
                foreach (var file in Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories))
                {
                    var ext = Path.GetExtension(file).ToLowerInvariant();
                    if (ext is not (".lnk" or ".exe")) continue;
                    var name = Path.GetFileNameWithoutExtension(file);
                    if (!string.IsNullOrWhiteSpace(name)) programs.Add((name, file));
                    if (programs.Count >= 800) break;
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        var unique = programs.GroupBy(p => p.Path, StringComparer.OrdinalIgnoreCase)
            .Select(g => g.First()).OrderBy(p => p.Name, StringComparer.CurrentCultureIgnoreCase).ToArray();
        var dialog = new Window { Owner = owner, Title = "从开始菜单选择程序", Width = 540, Height = 460,
            WindowStartupLocation = WindowStartupLocation.CenterOwner, ShowInTaskbar = false,
            ResizeMode = ResizeMode.CanResize, FontFamily = owner.FontFamily, FontSize = 14, Resources = owner.Resources };
        dialog.SetResourceReference(Window.BackgroundProperty, "SheetBrush");
        dialog.SetResourceReference(Window.ForegroundProperty, "TextBrush");
        var layout = new DockPanel { Margin = new Thickness(20) };
        var actions = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 12, 0, 0) };
        var cancel = Button("取消", () => dialog.DialogResult = false); cancel.IsCancel = true;
        var ok = Button("选择", () => dialog.DialogResult = true); ok.SetResourceReference(Control.BackgroundProperty, "SelectedBrush");
        actions.Children.Add(cancel); actions.Children.Add(ok);
        DockPanel.SetDock(actions, Dock.Bottom); layout.Children.Add(actions);
        var filter = new TextBox { MinHeight = 36, Margin = new Thickness(0, 0, 0, 10), ToolTip = "输入程序名称筛选" };
        EditorMenu.SetEnabled(filter, true);
        DockPanel.SetDock(filter, Dock.Top); layout.Children.Add(filter);
        var list = new ListBox();
        void Fill(string query)
        {
            list.Items.Clear();
            foreach (var (name, path) in unique)
                if (query.Length == 0 || name.Contains(query, StringComparison.OrdinalIgnoreCase) || path.Contains(query, StringComparison.OrdinalIgnoreCase))
                    list.Items.Add(new ListBoxItem { Content = name + "  —  " + path, Tag = path });
        }
        filter.TextChanged += (_, _) => Fill(filter.Text.Trim());
        list.MouseDoubleClick += (_, _) => { if (list.SelectedItem is ListBoxItem) dialog.DialogResult = true; };
        Fill(""); layout.Children.Add(list);
        dialog.Content = layout;
        return dialog.ShowDialog() == true && list.SelectedItem is ListBoxItem { Tag: string chosen } ? chosen : null;
    }
    private sealed class StepEditor : StackPanel
    {
        private readonly string kind;
        public string Caption => kind switch { "Open" => "打开目标", "Wait" => "等待", "Keys" => "窗口快捷键", _ => "外部脚本" };
        private readonly TextBox? target, args, working, seconds, process, title;
        public StepEditor(ShortcutStep step, Window owner)
        {
            kind = step.Kind;
            if (kind == "Wait") { seconds = Field(this,"等待秒数 · 1–3600",step.Seconds.ToString(),4); return; }
            target = Field(this,kind == "Keys" ? "快捷键 · 例如 Ctrl+S" : kind == "Script" ? "本机脚本路径 · ps1／bat／cmd" : "程序、文件、文件夹、.lnk 或 HTTPS 网址",step.Target);
            if (kind == "Keys")
            {
                process = Field(this,"程序名称 · 不含 .exe，例如 notepad",step.ProcessName,260);
                title = Field(this,"完整窗口标题 · 必须唯一吻合",step.WindowTitle,512);
                return;
            }
            var browseRow = new WrapPanel { HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0,8,0,0) };
            var browse = Button("浏览文件…",() => { var picker = new OpenFileDialog { Filter = kind == "Script" ? "脚本|*.ps1;*.bat;*.cmd" : "所有文件|*.*", CheckFileExists = true }; if (picker.ShowDialog(Window.GetWindow(this) ?? owner) == true) target.Text = picker.FileName; });
            browseRow.Children.Add(browse);
            if (kind == "Open")
            {
                var folder = Button("浏览文件夹…",() =>
                {
                    var picker = new OpenFolderDialog { Title = "选择文件夹" };
                    if (picker.ShowDialog(Window.GetWindow(this) ?? owner) == true) target.Text = picker.FolderName;
                });
                browseRow.Children.Add(folder);
                var startMenu = Button("开始菜单程序…",() =>
                {
                    if (PickStartMenuProgram(Window.GetWindow(this) ?? owner) is { } chosen) target.Text = chosen;
                });
                browseRow.Children.Add(startMenu);
            }
            Children.Add(browseRow);
            var advanced = new StackPanel { Visibility = step.Arguments.Length > 0 || step.WorkingDirectory.Length > 0 ? Visibility.Visible : Visibility.Collapsed };
            var expand = Button("高级选项  ⌄",() => advanced.Visibility = advanced.Visibility == Visibility.Visible ? Visibility.Collapsed : Visibility.Visible); expand.HorizontalAlignment = HorizontalAlignment.Left; expand.Margin = new Thickness(0,12,0,0); Children.Add(expand); Children.Add(advanced);
            if (kind == "Open") args = Field(advanced,"启动参数 · 仅程序适用",step.Arguments);
            working = Field(advanced,"工作目录 · 可留空",step.WorkingDirectory);
            if (kind == "Script") Children.Add(new TextBlock { Text = "一般权限执行；不绕过 PowerShell 原则。不接受额外参数。取消只停止此脚本程序，不保证能撤销脚本已做的修改。", TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0,8,0,0) });
        }
        public ShortcutStep Value => new(kind,target?.Text.Trim() ?? "",args?.Text ?? "",working?.Text.Trim() ?? "",int.TryParse(seconds?.Text,out var s) ? s : kind == "Wait" ? 0 : 1,process?.Text.Trim() ?? "",title?.Text ?? "");
    }
}
