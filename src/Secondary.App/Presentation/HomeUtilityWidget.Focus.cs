using System;
using System.Media;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using Secondary.Core;

namespace Secondary.App.Presentation;

// Pomodoro focus timer: alternating focus/break phases with a completed-cycle counter.
// Durations are stored in the widget settings (Minutes = focus, BreakMinutes = break);
// the running phase is kept in memory, like the countdown and stopwatch widgets.
public sealed partial class HomeUtilityWidget
{
    private bool pomodoroRunning, pomodoroFocusPhase = true, pomodoroFresh = true;
    private TimeSpan pomodoroRemaining;
    private DateTime pomodoroDeadline;
    private int pomodoroCompleted;
    private Button? pomodoroToggle;
    private TextBox? pomodoroFocusInput, pomodoroBreakInput;
    private TextBlock? pomodoroPhase, pomodoroCount;

    public int PomodoroCompleted => pomodoroCompleted;
    public bool PomodoroRunning => pomodoroRunning;
    public bool PomodoroOnFocus => pomodoroFocusPhase;

    private void RenderPomodoro()
    {
        pomodoroRemaining = TimeSpan.FromMinutes(Settings.Minutes);
        pomodoroPhase = new TextBlock { Text = "专注", FontSize = 12, FontWeight = FontWeights.SemiBold, HorizontalAlignment = HorizontalAlignment.Center, Margin = new Thickness(0, 6, 0, 0) };
        pomodoroPhase.SetResourceReference(TextBlock.ForegroundProperty, "AccentBrush");
        body.Children.Add(pomodoroPhase);
        body.Children.Add(numberHost);
        var row = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Center, Margin = new Thickness(0, 2, 0, 0) };
        row.Children.Add(new TextBlock { Text = "专注", FontSize = 12, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 0, 6, 0) });
        pomodoroFocusInput = DurationInput(Settings.Minutes, "专注分钟，1 至 180");
        row.Children.Add(pomodoroFocusInput);
        row.Children.Add(new TextBlock { Text = "休息", FontSize = 12, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(12, 0, 6, 0) });
        pomodoroBreakInput = DurationInput(Settings.BreakMinutes, "休息分钟，1 至 60");
        row.Children.Add(pomodoroBreakInput);
        body.Children.Add(row);
        var actions = new WrapPanel { HorizontalAlignment = HorizontalAlignment.Center };
        pomodoroToggle = ActionButton("开始", TogglePomodoro);
        pomodoroToggle.SetResourceReference(Control.BackgroundProperty, "SelectedBrush");
        actions.Children.Add(pomodoroToggle);
        actions.Children.Add(ActionButton("跳过", () => AdvancePomodoro(fromSkip: true)));
        actions.Children.Add(ActionButton("重置", ResetPomodoro));
        body.Children.Add(actions);
        pomodoroCount = new TextBlock { FontSize = 12, TextAlignment = TextAlignment.Center, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 8, 0, 0) };
        pomodoroCount.SetResourceReference(TextBlock.ForegroundProperty, "MutedBrush");
        body.Children.Add(pomodoroCount);
        body.Children.Add(status);
        status.Text = $"专注 {Settings.Minutes} 分钟，休息 {Settings.BreakMinutes} 分钟；切页后计时继续。";
        UpdatePomodoro();
    }

    private static TextBox DurationInput(int value, string automationName)
    {
        var box = new TextBox { Text = value.ToString(), Width = 48, MaxLength = 3, TextAlignment = TextAlignment.Center, Padding = new Thickness(6, 4, 6, 4) };
        box.SetResourceReference(StyleProperty, "WidgetInput");
        System.Windows.Automation.AutomationProperties.SetName(box, automationName);
        return box;
    }

    private TimeSpan PomodoroPhaseLength => TimeSpan.FromMinutes(pomodoroFocusPhase ? Settings.Minutes : Settings.BreakMinutes);

    private bool ApplyPomodoroInputs()
    {
        if (!int.TryParse(pomodoroFocusInput!.Text, out var focus) || focus is < 1 or > 180) { status.Text = "专注分钟请输入 1–180。"; return false; }
        if (!int.TryParse(pomodoroBreakInput!.Text, out var rest) || rest is < 1 or > 60) { status.Text = "休息分钟请输入 1–60。"; return false; }
        if (focus == Settings.Minutes && rest == Settings.BreakMinutes) return true;
        var next = Settings with { Minutes = focus, BreakMinutes = rest };
        if (SaveRequested?.Invoke(next) != true) { status.Text = "无法保存时间，请重试。"; return false; }
        Settings = next;
        pomodoroRemaining = PomodoroPhaseLength;
        return true;
    }

    private void TogglePomodoro()
    {
        if (pomodoroRunning)
        {
            pomodoroRemaining = pomodoroDeadline - DateTime.UtcNow;
            if (pomodoroRemaining < TimeSpan.Zero) pomodoroRemaining = TimeSpan.Zero;
            pomodoroRunning = false;
            pomodoroToggle!.Content = "继续";
            status.Text = "已暂停；切页不会停止计时。";
        }
        else
        {
            if (pomodoroFresh && !ApplyPomodoroInputs()) return;
            pomodoroFresh = false;
            if (pomodoroRemaining <= TimeSpan.Zero) pomodoroRemaining = PomodoroPhaseLength;
            pomodoroDeadline = DateTime.UtcNow + pomodoroRemaining;
            pomodoroRunning = true;
            pomodoroToggle!.Content = "暂停";
            status.Text = pomodoroFocusPhase ? "专注中，保持节奏。" : "休息中，放松一下。";
        }
        UpdatePomodoro();
    }

    private void ResetPomodoro()
    {
        pomodoroRunning = false;
        pomodoroFocusPhase = true;
        pomodoroFresh = true;
        pomodoroRemaining = TimeSpan.FromMinutes(Settings.Minutes);
        pomodoroToggle!.Content = "开始";
        status.Text = "已重置到专注阶段。";
        UpdatePomodoro();
    }

    private void AdvancePomodoro(bool fromSkip = false)
    {
        var finishedFocus = pomodoroFocusPhase;
        if (!fromSkip)
        {
            if (finishedFocus)
            {
                pomodoroCompleted++;
                status.Text = "专注完成，休息一下。";
            }
            else status.Text = "休息结束，继续专注。";
            try { (finishedFocus ? SystemSounds.Asterisk : SystemSounds.Exclamation).Play(); } catch (Exception) { }
        }
        else status.Text = pomodoroFocusPhase ? "已跳过专注，进入休息。" : "已跳过休息，回到专注。";
        pomodoroFocusPhase = !pomodoroFocusPhase;
        pomodoroFresh = true;
        pomodoroRemaining = PomodoroPhaseLength;
        if (pomodoroRunning) pomodoroDeadline = DateTime.UtcNow + pomodoroRemaining;
        if (pomodoroToggle is not null) pomodoroToggle.Content = pomodoroRunning ? "暂停" : "开始";
        UpdatePomodoro();
    }

    private void UpdatePomodoro()
    {
        if (pomodoroPhase is null || pomodoroToggle is null) return;
        if (pomodoroRunning)
        {
            var left = pomodoroDeadline - DateTime.UtcNow;
            if (left <= TimeSpan.Zero) { AdvancePomodoro(); return; }
            pomodoroRemaining = left;
        }
        var remaining = pomodoroRemaining < TimeSpan.Zero ? TimeSpan.Zero : pomodoroRemaining;
        // Round up so the full duration shows until a whole second has elapsed.
        var totalSeconds = (int)Math.Ceiling(remaining.TotalSeconds);
        readout.Text = $"{totalSeconds / 60:00}:{totalSeconds % 60:00}";
        pomodoroPhase.Text = pomodoroFocusPhase ? "专注" : "休息";
        pomodoroCount!.Text = $"已完成 {pomodoroCompleted} 个番茄 · 专注 {Settings.Minutes} 分 / 休息 {Settings.BreakMinutes} 分";
        pomodoroFocusInput!.IsEnabled = pomodoroBreakInput!.IsEnabled = !pomodoroRunning;
    }
}
