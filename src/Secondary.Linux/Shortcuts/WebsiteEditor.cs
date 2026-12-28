using System;
using Avalonia;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Secondary.Core;

namespace Secondary.Linux.Shortcuts;

// Web quick open dialog content for the Linux shell; same fields and wording as the WPF
// ShortcutDialogs.AddWebsite. Shown in the window's dialog layer like ShortcutEditor.
public sealed class WebsiteEditor : StackPanel
{
    private readonly string fallbackGroup;
    private readonly TextBox name, url, group, icon;
    private readonly TextBlock? placementHint;
    public bool Main { get; private set; }
    public RadioButton? LocalChoice { get; }
    public RadioButton? MainChoice { get; }
    public TextBox NameInput => name;
    public TextBox UrlInput => url;
    public TextBox GroupInput => group;
    public TextBlock Error { get; } = new() { TextWrapping = TextWrapping.Wrap, IsVisible = false, Margin = new Thickness(0, 0, 0, 12) };

    public WebsiteEditor(string defaultGroup, string? mainName = null, bool main = false, bool canChoose = false)
    {
        Main = main;
        fallbackGroup = string.IsNullOrWhiteSpace(defaultGroup) ? "日常" : defaultGroup.Trim();
        Error.Bind(TextBlock.ForegroundProperty, Error.GetResourceObservable("AccentBrush"));
        if (mainName is not null)
        {
            var placement = new StackPanel { Margin = new Thickness(0, 0, 0, 18) };
            placement.Children.Add(new TextBlock { Text = "保存与执行位置", FontSize = 16, FontWeight = FontWeight.SemiBold });
            if (canChoose)
            {
                var choices = new WrapPanel { Margin = new Thickness(0, 8, 0, 0) };
                LocalChoice = new RadioButton { Content = "本机", IsChecked = !main, GroupName = "WebsitePlacement", Margin = new Thickness(0, 0, 20, 0), MinHeight = 44 };
                MainChoice = new RadioButton { Content = "主机「" + mainName + "」", IsChecked = main, GroupName = "WebsitePlacement", MinHeight = 44 };
                LocalChoice.IsCheckedChanged += (_, _) => { if (LocalChoice.IsChecked == true) { Main = false; Describe(); } };
                MainChoice.IsCheckedChanged += (_, _) => { if (MainChoice.IsChecked == true) { Main = true; Describe(); } };
                choices.Children.Add(LocalChoice); choices.Children.Add(MainChoice);
                placement.Children.Add(choices);
            }
            else placement.Children.Add(new TextBlock { Text = main ? "主机「" + mainName + "」" : "本机", FontSize = 14, Margin = new Thickness(0, 8, 0, 0) });
            placementHint = new TextBlock { Classes = { "label" }, FontSize = 12, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 6, 0, 0) };
            placement.Children.Add(placementHint);
            Children.Add(placement);
        }
        var basic = new StackPanel();
        basic.Children.Add(new TextBlock { Text = "网页快开", FontSize = 16, FontWeight = FontWeight.SemiBold });
        basic.Children.Add(new TextBlock { Text = "只接受 http／https 网址；没写 https:// 会自动补上。保存不会打开网页。", Classes = { "label" }, FontSize = 12, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 6, 0, 0) });
        name = ShortcutEditor.Field(basic, "名称 · 可留空，默认使用网站域名", "", 80);
        url = ShortcutEditor.Field(basic, "网址 · 例如 bilibili.com 或 https://example.com", "", 2048);
        AutomationProperties.SetName(url, "网址");
        var metadata = new WrapPanel();
        var groupPanel = new StackPanel { Width = 200, Margin = new Thickness(0, 0, 16, 0) };
        var iconPanel = new StackPanel { Width = 160 };
        group = ShortcutEditor.Field(groupPanel, "分组", fallbackGroup, 40);
        icon = ShortcutEditor.Field(iconPanel, "图标／符号 · 可留空", "", 8);
        metadata.Children.Add(groupPanel); metadata.Children.Add(iconPanel);
        basic.Children.Add(metadata);
        var surface = new Border { Child = basic, Padding = new Thickness(16), CornerRadius = new CornerRadius(14), BorderThickness = new Thickness(1), Margin = new Thickness(0, 0, 0, 12) };
        surface.Bind(Border.BackgroundProperty, surface.GetResourceObservable("InsetBrush"));
        surface.Bind(Border.BorderBrushProperty, surface.GetResourceObservable("LineBrush"));
        Children.Add(surface);
        Describe();
    }

    private void Describe()
    {
        if (placementHint is not null) placementHint.Text = Main
            ? "存在主机上并在主机执行；第一次执行或内容变更后，需要在主机上确认。"
            : "存在这台设备并在这台设备执行。";
    }

    // Returns the new shortcut, or null with the reason shown when the input is not an http/https address.
    public ShortcutEntry? TryBuild()
    {
        if (!WebsiteShortcut.TryNormalize(url.Text, out var normalized, out var problem)) { ShowError(problem); return null; }
        try
        {
            var entry = WebsiteShortcut.Create(name.Text, normalized, string.IsNullOrWhiteSpace(group.Text) ? fallbackGroup : group.Text, icon.Text);
            Error.IsVisible = false;
            return entry;
        }
        catch (ArgumentException e) { ShowError(e.Message); return null; }
    }

    private void ShowError(string text) { Error.Text = text; Error.IsVisible = true; }
}
