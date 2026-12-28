using System.Globalization;

namespace Secondary.Core;

// Builds a one-step "open website" shortcut from what the user typed. Shared by both desktop
// apps so the toolbar's "add website" entry accepts the same input everywhere: bare domains
// get https:// added, only http/https addresses are accepted, and the name falls back to the host.
public static class WebsiteShortcut
{
    public static bool TryNormalize(string? input, out string url, out string problem)
    {
        url = ""; problem = "";
        var text = (input ?? "").Trim();
        if (text.Length == 0) { problem = "请输入网址，例如 example.com。"; return false; }
        if (text.Any(char.IsWhiteSpace)) { problem = "网址不能包含空白字符。"; return false; }
        if (!text.Contains("://", StringComparison.Ordinal))
        {
            if (!LooksLikeHost(text)) { problem = "只支持 http 或 https 网址，例如 https://example.com。"; return false; }
            text = "https://" + text;
        }
        if (!Uri.TryCreate(text, UriKind.Absolute, out var uri) || uri.Scheme is not ("http" or "https") || string.IsNullOrWhiteSpace(uri.Host))
        { problem = "只支持 http 或 https 网址，例如 https://example.com。"; return false; }
        url = uri.AbsoluteUri;
        return true;
    }

    // Accepts host[:port][/path]. A scheme-like prefix that is not a port (javascript:, mailto:,
    // file:, C:\...) is refused instead of being silently turned into an https address.
    private static bool LooksLikeHost(string text)
    {
        var colon = text.IndexOf(':');
        if (colon < 0) return true;
        var prefix = text[..colon];
        if (prefix.Length == 0 || !char.IsAsciiLetter(prefix[0]) || prefix.Any(c => !char.IsAsciiLetterOrDigit(c) && c is not ('.' or '-' or '+'))) return true;
        var end = text.IndexOfAny(['/', '?', '#'], colon + 1);
        var port = end < 0 ? text[(colon + 1)..] : text[(colon + 1)..end];
        return port.Length is > 0 and <= 5 && port.All(char.IsAsciiDigit) && int.Parse(port, CultureInfo.InvariantCulture) is > 0 and <= 65535;
    }

    // The host without a leading "www." makes a short, readable default tile label.
    public static string DefaultName(string url) =>
        Uri.TryCreate(url, UriKind.Absolute, out var uri) && !string.IsNullOrWhiteSpace(uri.Host)
            ? (uri.Host.StartsWith("www.", StringComparison.OrdinalIgnoreCase) && uri.Host.Length > 4 ? uri.Host[4..] : uri.Host)
            : "网站";

    public static ShortcutEntry Create(string? name, string? url, string group, string? icon = null)
    {
        if (!TryNormalize(url, out var normalized, out var problem)) throw new ArgumentException(problem, nameof(url));
        var chosen = string.IsNullOrWhiteSpace(name) ? DefaultName(normalized) : name.Trim();
        var entry = new ShortcutEntry(Guid.NewGuid().ToString("N"), chosen, string.IsNullOrWhiteSpace(group) ? "日常" : group.Trim(),
            string.IsNullOrWhiteSpace(icon) ? "↗" : icon.Trim(), [new ShortcutStep("Open", normalized)]);
        if (ShortcutPolicy.Validate(entry) is { } invalid) throw new ArgumentException(invalid, nameof(name));
        return entry;
    }
}
