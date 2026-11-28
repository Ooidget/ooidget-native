// SPDX-License-Identifier: MIT
// Disabled unless a caller supplies an owned trace output filename explicitly.
using System.Runtime.InteropServices;

namespace WinuiRef;

static class NativeTrace {
    static bool enabled;
    public static bool Enabled => enabled;
    [DllImport("ooidget_winui_trace", CharSet = CharSet.Unicode)]
    static extern int TraceStart(string path);
    [DllImport("ooidget_winui_trace", CharSet = CharSet.Ansi)]
    static extern void TraceMark(string name);
    [DllImport("ooidget_winui_trace")]
    static extern void TraceStop();

    public static void Start()
    {
        string path = Environment.GetEnvironmentVariable("OOIDGET_REFERENCE_TRACE");
        if (string.IsNullOrEmpty(path)) return;
        var files = new Dictionary<string, string>();
        foreach (var name in new[] { "WinuiRef.dll", "Microsoft.ui.xaml.dll", "ooidget_winui_trace.dll" })
            files[name] = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, name)))).ToLowerInvariant();
        File.WriteAllText(path + ".producer.json", System.Text.Json.JsonSerializer.Serialize(new { files, ownedProcess = Environment.ProcessId }));
        Marshal.ThrowExceptionForHR(TraceStart(path));
        enabled = true;
    }
    public static void Mark(string name)
    {
        if (enabled) TraceMark(name);
    }
    public static void Stop()
    {
        if (enabled) {
            TraceStop();
            enabled = false;
        }
    }
}
