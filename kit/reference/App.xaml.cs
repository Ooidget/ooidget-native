// Owned WinUI reference controls: visual states, XAML/Composition properties,
// RTB control captures and one supplemental HWND capture. No desktop input or
// activation. Unsupported popups and focus evidence are reported explicitly.
// WinuiRef.exe <shots dir> [<component>.]
using System.Runtime.InteropServices.WindowsRuntime;
using System.Runtime.InteropServices;
using System.Text.Json;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;

namespace WinuiRef;

public partial class App : Application {
    readonly string dir = Environment.GetCommandLineArgs().Skip(1).FirstOrDefault() ?? ".";
    readonly string only = Environment.GetCommandLineArgs().Skip(2).FirstOrDefault() ?? "";   // (a component's cases alone: a crash costs only its own)
    Window win;
    Microsoft.UI.Xaml.Hosting.DesktopWindowXamlSource island;
    readonly double requestedScale = ReadScale();
    static double ReadScale()
    {
        string value = Environment.GetEnvironmentVariable("OOIDGET_REFERENCE_SCALE") ?? "1";
        double scale = double.Parse(value, System.Globalization.CultureInfo.InvariantCulture);
        if (scale != 1 && scale != 1.5 && scale != 2) throw new ArgumentOutOfRangeException("OOIDGET_REFERENCE_SCALE");
        return scale;
    }
    static readonly string ExecutableHash = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(File.ReadAllBytes(typeof(App).Assembly.Location)));
    static readonly string RuntimeHash = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, "Microsoft.ui.xaml.dll"))));
    static string
    CaptureKey(string file) => Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(System.Text.Encoding.UTF8.GetBytes(ExecutableHash + RuntimeHash + File.ReadAllText(file))));
    public App()
    {
        NativeTrace.Start();
        InitializeComponent();
    }

    protected override void OnLaunched(LaunchActivatedEventArgs e)
    {
        win = new Window();
        win.Title = "Reference";
        var root = new Grid();
        if (requestedScale == 1) win.Content = root;
        else {
            // A real WinUI 3 island owns its DPI. This never changes monitor DPI
            // or a Windows setting, and performs no bitmap resampling.
            island = new Microsoft.UI.Xaml.Hosting.DesktopWindowXamlSource();
            island.Initialize(win.AppWindow.Id);
            island.SiteBridge.MoveAndResize(new Windows.Graphics.RectInt32(0, 0, 900, 700));
            island.SiteBridge.OverrideScale = (float)requestedScale;
            island.Content = root;
            island.SiteBridge.Show();
        }
        win.AppWindow.MoveAndResize(new Windows.Graphics.RectInt32(-20000, -20000, 900, 700));   // (off the screen)
        root.Loaded += async (_, _) =>
        {
            try {
                await Run(root);
                NativeTrace.Mark("owned-window.hwnd");
                CaptureOwnedWindow();
                NativeTrace.Stop();
                island?.Dispose();
                win.Close();
                Exit();
            } catch (Exception error) {
                NativeTrace.Stop();
                File.WriteAllText(Path.Combine(dir, "_error.txt"), error.ToString());
                Environment.Exit(1);
            }
        };
        // Show only our off-screen window, explicitly without activation.
        win.AppWindow.Show(false);
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeRect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)]
    struct NativePoint { public int X, Y; }
    [DllImport("user32.dll")]
    static extern bool ClientToScreen(IntPtr window, ref NativePoint point);
    [StructLayout(LayoutKind.Sequential)]
    struct BitmapHeader {
        public uint Size;
        public int Width, Height;
        public ushort Planes, BitCount;
        public uint Compression, SizeImage;
        public int XPelsPerMeter, YPelsPerMeter;
        public uint ClrUsed, ClrImportant;
    }
    [DllImport("user32.dll")]
    static extern bool GetWindowRect(IntPtr window, out NativeRect rect);
    [DllImport("user32.dll")]
    static extern uint GetDpiForWindow(IntPtr window);
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll")]
    static extern IntPtr GetDC(IntPtr window);
    [DllImport("user32.dll")]
    static extern int ReleaseDC(IntPtr window, IntPtr dc);
    [DllImport("user32.dll")]
    static extern bool PrintWindow(IntPtr window, IntPtr dc, uint flags);
    [DllImport("gdi32.dll")]
    static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport("gdi32.dll")]
    static extern bool DeleteDC(IntPtr dc);
    [DllImport("gdi32.dll")]
    static extern bool DeleteObject(IntPtr value);
    [DllImport("gdi32.dll")]
    static extern IntPtr SelectObject(IntPtr dc, IntPtr value);
    [DllImport("gdi32.dll")]
    static extern IntPtr CreateDIBSection(IntPtr dc, ref BitmapHeader info, uint usage, out IntPtr bits, IntPtr section, uint offset);

    // Supplemental HWND capture, exclusively of this process's window. It never
    // reads screen pixels. PrintWindow may omit GPU/Composition content: retain
    // its success/variance evidence and do not treat a blank result as a baseline.
    void CaptureOwnedWindow()
    {
        var hwnd = WinRT.Interop.WindowNative.GetWindowHandle(win);
        GetWindowThreadProcessId(hwnd, out uint owner);
        if (owner != Environment.ProcessId) throw new InvalidOperationException("Foreign HWND rejected");
        if (!GetWindowRect(hwnd, out var rect)) throw new InvalidOperationException("GetWindowRect failed");
        var origin = new NativePoint();
        if (!ClientToScreen(hwnd, ref origin)) throw new InvalidOperationException("ClientToScreen failed");
        int width = rect.Right - rect.Left, height = rect.Bottom - rect.Top;
        if (width <= 0 || height <= 0 || width > 4096 || height > 4096) throw new InvalidOperationException("Unexpected owned-window bounds");
        IntPtr source = GetDC(hwnd), memory = IntPtr.Zero, bitmap = IntPtr.Zero, old = IntPtr.Zero;
        try {
            memory = CreateCompatibleDC(source);
            var header = new BitmapHeader { Size = 40, Width = width, Height = -height, Planes = 1, BitCount = 32 };
            bitmap = CreateDIBSection(source, ref header, 0, out var bits, IntPtr.Zero, 0);
            if (source == IntPtr.Zero || memory == IntPtr.Zero || bitmap == IntPtr.Zero) throw new InvalidOperationException("Owned-window capture allocation failed");
            old = SelectObject(memory, bitmap);
            bool success = PrintWindow(hwnd, memory, 2);
            var pixels = new byte[checked(width * height * 4)];
            Marshal.Copy(bits, pixels, 0, pixels.Length);
            int minimum = 255, maximum = 0;
            for (int i = 0; i < pixels.Length; i += 4) {
                for (int k = 0; k < 3; k++) {
                    minimum = Math.Min(minimum, pixels[i + k]);
                    maximum = Math.Max(maximum, pixels[i + k]);
                }
                pixels[i + 3] = 255;
            }
            var status = new { method = "PrintWindow(PW_RENDERFULLCONTENT)",
                               owned = true,
                               actualWindowDpi = GetDpiForWindow(hwnd),
                               captionStateApi = "OS nonclient chrome has no XAML VisualStateManager",
                               success,
                               width,
                               height,
                               clientOffset = new[] { origin.X - rect.Left, origin.Y - rect.Top },
                               channelRange = maximum - minimum,
                               compositionCompleteness = "unverified",
                               referenceExecutableSha256 = ExecutableHash };
            Put(Path.Combine(dir, "owned-window.json"), System.Text.Encoding.UTF8.GetBytes(JsonSerializer.Serialize(status)));
            if (success && maximum > minimum) {
                var data = new byte[8 + pixels.Length];
                BitConverter.GetBytes(width).CopyTo(data, 0);
                BitConverter.GetBytes(height).CopyTo(data, 4);
                pixels.CopyTo(data, 8);
                Put(Path.Combine(dir, "owned-window.bgra"), data);
            }
        } finally {
            ReleaseCapture(source, memory, bitmap, old, hwnd);
        }
    }

    static void ReleaseCapture(IntPtr source, IntPtr memory, IntPtr bitmap, IntPtr old, IntPtr hwnd)
    {
        if (old != IntPtr.Zero) SelectObject(memory, old);
        if (bitmap != IntPtr.Zero) DeleteObject(bitmap);
        if (memory != IntPtr.Zero) DeleteDC(memory);
        if (source != IntPtr.Zero) ReleaseDC(hwnd, source);
    }

    static string[] CurrentStates(Control control)
    {
        var result = new List<string>();
        void Read(DependencyObject at)
        {
            if (at is FrameworkElement element)
                foreach (var group in VisualStateManager.GetVisualStateGroups(element))
                    if (group.CurrentState != null) result.Add(group.CurrentState.Name);
            for (int i = 0; i < VisualTreeHelper.GetChildrenCount(at); i++) {
                var child = VisualTreeHelper.GetChild(at, i);
                if (child is not Control) Read(child);
            }
        }
        Read(control);
        return result.Distinct().ToArray();
    }

    sealed class NativeStateRejected : Exception {
        public NativeStateRejected(string message) : base(message) {}
    }

    static async Task<RenderTargetBitmap> RenderBounded(FrameworkElement element)
    {
        var bitmap = new RenderTargetBitmap();
        await bitmap.RenderAsync(element).AsTask().WaitAsync(TimeSpan.FromSeconds(3));
        return bitmap;
    }

    // Validate live groups on both sides of the snapshot. A successful state
    // request alone is insufficient; repeated-frame stability is a separate gate.
    static async Task<(RenderTargetBitmap bitmap, string[] states)> VerifiedRender(FrameworkElement outer, FrameworkElement target, string[] requested)
    {
        requested ??= Array.Empty<string>();
        if (target is Control control)
            foreach (var state in requested)
                if (!VisualStateManager.GoToState(control, state, false)) throw new NativeStateRejected("Native state unavailable: " + state);
        outer.UpdateLayout();
        var before = target is Control c0 ? CurrentStates(c0) : Array.Empty<string>();
        var bitmap = await RenderBounded(outer);
        var after = target is Control c1 ? CurrentStates(c1) : Array.Empty<string>();
        if (!requested.All(state => before.Contains(state) && after.Contains(state))) throw new NativeStateRejected("Native state changed during the snapshot");
        return (bitmap, after);
    }

    static Windows.UI.Color Hex(string h) => Windows.UI.Color.FromArgb(255, Convert.ToByte(h.Substring(1, 2), 16), Convert.ToByte(h.Substring(3, 2), 16), Convert.ToByte(h.Substring(5, 2), 16));
    static string Str(JsonElement s, string k, string d = "") => s.TryGetProperty(k, out var v) && v.ValueKind == JsonValueKind.String ? v.GetString() : d;
    static bool Flag(JsonElement s, string k) => s.TryGetProperty(k, out var v) && (v.ValueKind == JsonValueKind.True || (v.ValueKind == JsonValueKind.String && v.GetString() == "Dark"));
    static double Num(JsonElement s, string k, double d) => s.TryGetProperty(k, out var v) && v.ValueKind == JsonValueKind.Number ? v.GetDouble() : d;

    async Task Run(Grid root)
    {
        var errorFile = Path.Combine(dir, "_error.txt");
        if (File.Exists(errorFile)) File.Delete(errorFile);
        foreach (var log in new[] { "_unsupported.jsonl", "_rejected.jsonl", "_states.jsonl" }) {
            var path = Path.Combine(dir, log);
            if (File.Exists(path)) File.Delete(path);
        }
        {
            var warm = new Grid { Width = 100, Height = 40 };
            warm.Children.Add(new Button { Content = "warm" });
            root.Children.Add(warm);
            warm.UpdateLayout();
            await Task.Delay(100);
            await RenderBounded(warm);
            root.Children.Clear();
        }   // (a first control drawn and dropped: a run resumed at a list no longer the first thing XAML lays out - it crashed there)
        foreach (var file in Directory.GetFiles(dir, only + "*.case.json").OrderBy(x => x)) {
            try {
                await CaptureCase(file, root);
            } catch (Exception error) {
                Invalidate(Path.GetFileName(file)[..^10]);
                File.AppendAllText(Path.Combine(dir, "_rejected.jsonl"), JsonSerializer.Serialize(new { name = Path.GetFileName(file), reason = error.Message }) + "\n");
            }
        }
    }

    void Invalidate(string name)
    {
        foreach (var suffix in new[] { ".ref.bgra", ".ref.json", ".provenance.json", ".capture-key" }) {
            var file = Path.Combine(dir, name + suffix);
            if (File.Exists(file)) File.Delete(file);
        }
    }

    sealed record FrameInput(string Component, JsonElement State, int Width, int Height, string Page);

    static async Task<(Grid box, Grid outer, FrameworkElement target)> Attach(Grid root, FrameworkElement control, FrameInput input)
    {
        var (comp, s, w, h, page) = input;
        bool off = Flag(s, "disabled");
        // (an item - a NavigationViewItem, a ListViewItem: laid out in its container, its state put on it, the case's box cut at it)
        var itemType = comp switch { "winui_nav" => typeof(NavigationViewItem), "winui_list" => typeof(ListViewItem),
                                     _ => null };
        int bw = itemType != null ? w + 120 : w, bh = itemType != null ? 400 : h;
        var box = new Grid { Width = bw,
                             Height = bh,
                             Background = new SolidColorBrush(Hex(page)),
                             RequestedTheme = Flag(s, "dark") ? ElementTheme.Dark : ElementTheme.Light,
                             HorizontalAlignment = HorizontalAlignment.Left,
                             VerticalAlignment = VerticalAlignment.Top };
        box.Children.Add(control);
        // (a frame round it, filled - RenderTargetBitmap frames what is drawn, so a control drawing past its box, a focus highlight,
        // would move the picture: the frame's fill fixes the bounds; the case's box is cut out of it after, clipped as the kit's is)
        var outer =
            new Grid { Width = bw + 16, Height = bh + 16, Background = new SolidColorBrush(Hex(page)), HorizontalAlignment = HorizontalAlignment.Left, VerticalAlignment = VerticalAlignment.Top };
        box.Margin = new Thickness(8);
        outer.Children.Add(box);
        root.Children.Clear();
        root.Children.Add(outer);
        if (off && control is Control cc) cc.IsEnabled = false;
        box.UpdateLayout();
        await Task.Delay(30);
        var target = control;
        if (itemType != null) target = Find(box, itemType) ?? control;
        if (control is MenuFlyoutPresenter presenter && presenter.Items.Count > 0) {
            // MenuFlyout normally supplies desktop narrow padding and a shared
            // check column. Request the native groups without opening a popup.
            foreach (Control item in presenter.Items) {
                bool narrow = VisualStateManager.GoToState(item, "NarrowPadding", false);
                bool check = item is ToggleMenuFlyoutItem || VisualStateManager.GoToState(item, "CheckPlaceholder", false);
                if (!narrow || !check)
                    throw new NativeStateRejected($"Native menu layout unavailable: {item.GetType().Name}, narrow={narrow}, check={check}, groups={string.Join(',', CurrentStates(item))}");
            }
            // RTB excludes acrylic composition. Compare only its declared
            // fallback and keep full backdrop certification pending.
            if (presenter.Background is AcrylicBrush acrylic)
                presenter.Background = new AcrylicBrush { AlwaysUseFallback = true, FallbackColor = acrylic.FallbackColor };
            target = (FrameworkElement)presenter.Items[Math.Clamp((int)Num(s, "hot", 0), 0, presenter.Items.Count - 1)];
        }
        return (box, outer, target);
    }

    void ApplyState(FrameworkElement target, JsonElement s, string[] state, string name)
    {
        bool off = Flag(s, "disabled");
        if (target is Control ctl) {

            if (state != null && !off)
                foreach (var st in state) {
                    bool applied = VisualStateManager.GoToState(ctl, st, false);
                    File.AppendAllText(Path.Combine(dir, "_states.jsonl"), JsonSerializer.Serialize(new { name, state = st, applied }) + "\n");
                }
            if (Flag(s, "selectAll") && !off && ctl is TextBox tbx) tbx.SelectAll();
        }
    }

    static bool NeedsIsolatedSession(string component, JsonElement state) => Flag(state, "selectAll") || component is "winui_dialog" or "winui_combo_list";

    async Task CaptureCase(string f, Grid root)
    {
        var name = Path.GetFileName(f)[..^ 10];
        var done = Path.Combine(dir, name + ".ref.bgra");   // (drawn already, since its case was written: a run that stopped part way picked up)
        var keyFile = Path.Combine(dir, name + ".capture-key");
        if (!NativeTrace.Enabled && File.Exists(done) && File.Exists(keyFile) && File.ReadAllText(keyFile) == CaptureKey(f)) return;
        Invalidate(name);
        NativeTrace.Mark(name);
        var c = JsonDocument.Parse(File.ReadAllText(f)).RootElement;
        if (Num(c, "scale", 1) != requestedScale) throw new InvalidOperationException("Case scale and owned host scale differ");
        var comp = c.GetProperty("component").GetString();
        var s = c.GetProperty("state");
        int w = c.GetProperty("w").GetInt32(), h = c.GetProperty("h").GetInt32();
        var page = c.TryGetProperty("page", out var pg) ? pg.GetString() : "#f3f3f3";
        var force = Str(s, "force");
        bool off = Flag(s, "disabled");
        if (NeedsIsolatedSession(comp, s)) {
            File.AppendAllText(Path.Combine(dir, "_unsupported.jsonl"), JsonSerializer.Serialize(new { name, reason = "Popup activation or system-focus isolation not verified" }) + "\n");
            return;
        }
        var (control, state) = Build(comp, s, w, h, force);
        if (control == null) {
            File.AppendAllText(Path.Combine(dir, "_unsupported.jsonl"), JsonSerializer.Serialize(new { name, reason = comp == "winui_titlebar" ? "AppWindow caption is OS nonclient chrome, not a XAML control. Owned HWND capture records actual DPI; no public VSM API can request caption hover/press or per-window nonclient DPI." : "No real native control mapped for this case" }) + "\n");
            return;
        }
        var (box, outer, target) = await Attach(root, control, new FrameInput(comp, s, w, h, page));
        ApplyState(target, s, state, name);
        box.UpdateLayout();
        await Task.Delay(450);   // (past the longest of its transitions - 250 ms: the state as it ends, not on its way)
        bool cropItem = comp is "winui_nav" or "winui_list";
        var at = !cropItem ? new Windows.Foundation.Point(0, 0) : target.TransformToVisual(box).TransformPoint(new Windows.Foundation.Point(0, 0));
        int ox = 8 + (int)Math.Round(at.X), oy = 8 + (int)Math.Round(at.Y) - (!cropItem ? 0 : (h - (int)Math.Round(target.ActualHeight)) / 2);   // (an item centred in the case's box)
        var top = cropItem ? target : box;
        double scale = top.XamlRoot.RasterizationScale;
        if (Math.Abs(scale - requestedScale) > 0.001) throw new NotSupportedException("Actual XAML rasterization scale differs from the requested native scale");
        int pixelWidth = checked((int)Math.Round(w * scale)), pixelHeight = checked((int)Math.Round(h * scale));
        ox = checked((int)Math.Round(ox * scale));
        oy = checked((int)Math.Round(oy * scale));
        var metadata = new { toolkit = typeof(Control).Assembly.GetName().Version.ToString(),
                             referenceExecutableSha256 = ExecutableHash,
                             nativeRuntimeSha256 = RuntimeHash,
                             signature = CaptureKey(f),
                             os = Environment.OSVersion.Version.ToString(),
                             requestedScale,
                             actualRasterizationScale = top.XamlRoot.RasterizationScale,
                             capture = "RenderTargetBitmap; composition effects excluded",
                             states = state,
                             focus = "VSM only; keyboard focus not requested" };
        // Materialize public visuals before stabilization so introspection
        // cannot trigger a first-frame state reset after the captured image.
        _ = Tree(top, top);
        var requested = off ? Array.Empty<string>() : state ?? Array.Empty<string>();
        NativeTrace.Mark(name + ".rtb");
        var verified = await VerifiedRender(outer, target, requested);
        var rtb = verified.bitmap;
        Put(Path.Combine(dir, name + ".provenance.json"),
            System.Text.Encoding.UTF8.GetBytes(JsonSerializer.Serialize(new { capture = metadata, verified.states, visualStateVerified = true, repeatability = "unverified", signature = CaptureKey(f),
                                                                              referenceExecutableSha256 = ExecutableHash, nativeRuntimeSha256 = RuntimeHash })));
        Put(Path.Combine(dir, name + ".ref.json"), System.Text.Encoding.UTF8.GetBytes(JsonSerializer.Serialize(Tree(top, top), new JsonSerializerOptions { MaxDepth = 128 })));
        var all = (await rtb.GetPixelsAsync()).ToArray();
        if (ox < 0 || oy < 0 || ox + pixelWidth > rtb.PixelWidth || oy + pixelHeight > rtb.PixelHeight) throw new InvalidOperationException("Native pixel crop exceeds the rendered target");
        var px = new byte[pixelWidth * pixelHeight * 4];
        for (int y = 0; y < pixelHeight; y++) Array.Copy(all, ((y + oy) * rtb.PixelWidth + ox) * 4, px, y * pixelWidth * 4, pixelWidth * 4);
        var bgra = new byte[8 + px.Length];
        BitConverter.GetBytes((uint)pixelWidth).CopyTo(bgra, 0);
        BitConverter.GetBytes((uint)pixelHeight).CopyTo(bgra, 4);
        px.CopyTo(bgra, 8);
        Put(Path.Combine(dir, name + ".ref.bgra"), bgra);
        Put(keyFile, System.Text.Encoding.UTF8.GetBytes(CaptureKey(f)));
    }

    static void Put(string path, byte[] bytes)
    {
        var tmp = path + ".part";
        File.WriteAllBytes(tmp, bytes);
        File.Move(tmp, path, true);
    }   // (whole or not at all: a crash leaves no half picture)

    static FrameworkElement Find(DependencyObject at, Type t)
    {
        if (at is FrameworkElement f && t.IsInstanceOfType(f) && f.ActualWidth > 0) return f;
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(at); i++)
            if (Find(VisualTreeHelper.GetChild(at, i), t) is FrameworkElement r) return r;
        return null;
    }

    // the visual tree as laid out: each part's type, name, box (in the case's), and how it is painted
    static string Paint(Brush b) => b switch { SolidColorBrush s => $"#{s.Color.R:x2}{s.Color.G:x2}{s.Color.B:x2}{(byte)(s.Color.A * s.Opacity):x2}",
                                               LinearGradientBrush g => "linear(" +
                                                                        string.Join(",", g.GradientStops.Select(t => $"#{t.Color.R:x2}{t.Color.G:x2}{t.Color.B:x2}{t.Color.A:x2}@{t.Offset:0.###}")) +
                                                                        $" {g.StartPoint.X:0.##},{g.StartPoint.Y:0.##}>{g.EndPoint.X:0.##},{g.EndPoint.Y:0.##} {g.MappingMode})",
                                               null => null,
                                               _ => b.GetType().Name };
    // Keep unquantized opacity separately from source RGBA. The legacy hex
    // string rounds their product and cannot prove equality for e.g. 90% accent.
    static object BrushData(Brush brush) => brush switch {
        null => null,
        SolidColorBrush solid => new { type = brush.GetType().Name, opacity = solid.Opacity,
            rgba = new[] { (int)solid.Color.R, solid.Color.G, solid.Color.B, solid.Color.A } },
        LinearGradientBrush gradient => new { type = brush.GetType().Name, opacity = gradient.Opacity,
            start = new[] { gradient.StartPoint.X, gradient.StartPoint.Y },
            end = new[] { gradient.EndPoint.X, gradient.EndPoint.Y }, mapping = gradient.MappingMode.ToString(),
            stops = gradient.GradientStops.Select(stop => new { offset = stop.Offset,
                rgba = new[] { (int)stop.Color.R, stop.Color.G, stop.Color.B, stop.Color.A } }).ToArray() },
        _ => new { type = brush.GetType().Name, opacity = brush.Opacity }
    };

    static void PaintProperties(FrameworkElement at, Dictionary<string, object> d)
    {
        switch (at) {
        case Border b:
            d["backgroundSizing"] = b.BackgroundSizing.ToString();
            d["fillData"] = BrushData(b.Background);
            d["strokeData"] = BrushData(b.BorderBrush);
            d["fill"] = Paint(b.Background);
            d["stroke"] = Paint(b.BorderBrush);
            d["thickness"] = $"{b.BorderThickness.Left},{b.BorderThickness.Top},{b.BorderThickness.Right},{b.BorderThickness.Bottom}";
            d["radius"] = $"{b.CornerRadius.TopLeft},{b.CornerRadius.TopRight},{b.CornerRadius.BottomRight},{b.CornerRadius.BottomLeft}";
            break;
        case Grid g:
            d["backgroundSizing"] = g.BackgroundSizing.ToString();
            d["fillData"] = BrushData(g.Background);
            d["strokeData"] = BrushData(g.BorderBrush);
            if (g.Background != null) d["fill"] = Paint(g.Background);
            if (g.BorderBrush != null) {
                d["stroke"] = Paint(g.BorderBrush);
                d["thickness"] = $"{g.BorderThickness.Left},{g.BorderThickness.Top},{g.BorderThickness.Right},{g.BorderThickness.Bottom}";
            }
            d["radius"] = $"{g.CornerRadius.TopLeft}";
            break;
        case ContentPresenter c:
            d["backgroundSizing"] = c.BackgroundSizing.ToString();
            d["fillData"] = BrushData(c.Background);
            d["strokeData"] = BrushData(c.BorderBrush);
            if (c.Background != null) d["fill"] = Paint(c.Background);
            if (c.BorderBrush != null) {
                d["stroke"] = Paint(c.BorderBrush);
                d["thickness"] = $"{c.BorderThickness.Left},{c.BorderThickness.Top},{c.BorderThickness.Right},{c.BorderThickness.Bottom}";
            }
            d["radius"] = $"{c.CornerRadius.TopLeft}";
            d["fg"] = Paint(c.Foreground);
            break;
        case Microsoft.UI.Xaml.Shapes.Shape s:
            d["fillData"] = BrushData(s.Fill);
            d["strokeData"] = BrushData(s.Stroke);
            d["fill"] = Paint(s.Fill);
            d["stroke"] = Paint(s.Stroke);
            d["strokeWidth"] = s.StrokeThickness;
            if (s is Microsoft.UI.Xaml.Shapes.Rectangle r) d["radius"] = $"{r.RadiusX},{r.RadiusY}";
            break;
        case TextBlock t:
            d["baseline"] = t.BaselineOffset;
            d["text"] = t.Text;
            d["size"] = t.FontSize;
            d["weight"] = t.FontWeight.Weight;
            d["font"] = t.FontFamily?.Source;
            d["fgData"] = BrushData(t.Foreground);
            d["fg"] = Paint(t.Foreground);
            break;
        case FontIcon f:
            d["glyph"] = ((int)f.Glyph[0]).ToString("x4");
            d["size"] = f.FontSize;
            d["fgData"] = BrushData(f.Foreground);
            d["fg"] = Paint(f.Foreground);
            d["font"] = f.FontFamily?.Source;
            break;
        }
    }

    static List<Dictionary<string, object>> Tree(FrameworkElement root, FrameworkElement at, List<Dictionary<string, object>> list = null, string path = "0")
    {
        list ??= new();
        if (at.XamlRoot != null) {
            var p = at.TransformToVisual(root).TransformPoint(new Windows.Foundation.Point(0, 0));
            var d = new Dictionary<string, object> { ["type"] = at.GetType().Name, ["name"] = at.Name,
                                                     ["box"] = new[] { Math.Round(p.X, 2), Math.Round(p.Y, 2), Math.Round(at.ActualWidth, 2), Math.Round(at.ActualHeight, 2) } };
            d["path"] = path;
            d["parent"] = path.Contains('/') ? path[..path.LastIndexOf('/')] : null;
            d["visibility"] = at.Visibility.ToString();
            d["opacity"] = at.Opacity;
            d["margin"] = new[] { at.Margin.Left, at.Margin.Top, at.Margin.Right, at.Margin.Bottom };
            if (at is Control baseControl) {
                d["padding"] = new[] { baseControl.Padding.Left, baseControl.Padding.Top, baseControl.Padding.Right, baseControl.Padding.Bottom };
                d["font"] = baseControl.FontFamily?.Source;
                d["size"] = baseControl.FontSize;
                d["weight"] = baseControl.FontWeight.Weight;
                d["fgData"] = BrushData(baseControl.Foreground);
                d["fg"] = Paint(baseControl.Foreground);
                d["background"] = Paint(baseControl.Background);
            }
            var visual = Microsoft.UI.Xaml.Hosting.ElementCompositionPreview.GetElementVisual(at);
            d["compositionTree"] = CompositionDetails.Read(visual);
            d["composition"] = new { type = visual.GetType().Name,
                                     size = new[] { visual.Size.X, visual.Size.Y },
                                     offset = new[] { visual.Offset.X, visual.Offset.Y, visual.Offset.Z },
                                     scale = new[] { visual.Scale.X, visual.Scale.Y, visual.Scale.Z },
                                     opacity = visual.Opacity,
                                     rotationRadians = visual.RotationAngle };
            if (at.RenderTransform is not null and not MatrixTransform)
                d["transform"] = at.RenderTransform switch { ScaleTransform s => $"scale {s.ScaleX} {s.ScaleY}", TranslateTransform t => $"translate {t.X} {t.Y}",
                                                             CompositeTransform c => $"composite {c.ScaleX} {c.ScaleY} {c.TranslateX} {c.TranslateY}", var x => x.GetType().Name };
            PaintProperties(at, d);
            list.Add(d);
        }
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(at); i++)
            if (VisualTreeHelper.GetChild(at, i) is FrameworkElement c) Tree(root, c, list, path + "/" + i);
        return list;
    }

    // a settings card (Windows 11 Settings' row, as the Windows Community Toolkit's SettingsCard draws it - its template's
    // numbers: 68 high at least, padding 16, a 20 icon 2,0,20,0, the header body text, the description caption secondary, a
    // clickable card's chevron E974 13) - or, expandable, WinUI's own Expander with that card as its header
    static FrameworkElement Card(JsonElement s, int w, bool expander, bool clickable)
    {
        static string Esc(string t) => System.Security.SecurityElement.Escape(t);
        var desc = Str(s, "description") == "" ?
                       "" :
                       $"<TextBlock Text=\"{Esc(Str(s, "description"))}\" Style=\"{{StaticResource CaptionTextBlockStyle}}\" Foreground=\"{{ThemeResource TextFillColorSecondaryBrush}}\"/>";
        var chev = clickable && !expander ? "<FontIcon Grid.Column=\"2\" Glyph=\"&#xE974;\" FontSize=\"13\" Margin=\"14,0,0,0\" Foreground=\"{ThemeResource TextFillColorSecondaryBrush}\"/>" : "";
        var row = "<Grid VerticalAlignment=\"Center\"><Grid.ColumnDefinitions><ColumnDefinition Width=\"Auto\"/><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>" +
                  "<FontIcon Glyph=\"&#xE790;\" FontSize=\"20\" Margin=\"2,0,20,0\" VerticalAlignment=\"Center\"/>" +
                  $"<StackPanel Grid.Column=\"1\" VerticalAlignment=\"Center\"><TextBlock Text=\"{Esc(Str(s, "header", "Header"))}\"/>{desc}</StackPanel>{chev}</Grid>";
        var xaml =
            expander ?
                $"<Expander IsExpanded=\"{(Flag(s, "expanded") ? "True" : "False")}\" Width=\"{w}\" HorizontalAlignment=\"Left\" VerticalAlignment=\"Top\" HorizontalContentAlignment=\"Stretch\"><Expander.Header>{row}</Expander.Header><TextBlock Text=\"{Esc(Str(s, "content", "Content"))}\"/></Expander>" :
                $"<Border Width=\"{w}\" MinHeight=\"68\" Padding=\"16\" CornerRadius=\"4\" BorderThickness=\"1\" Background=\"{{ThemeResource CardBackgroundFillColorDefaultBrush}}\" BorderBrush=\"{{ThemeResource CardStrokeColorDefaultBrush}}\" HorizontalAlignment=\"Left\" VerticalAlignment=\"Top\">{row}</Border>";
        return (FrameworkElement)Microsoft.UI.Xaml.Markup.XamlReader.Load(xaml.Insert(xaml.IndexOf(' '), " xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\""));
    }

    // the WinUI control a kit component replicates, and the visual states that put it in the case's state
    sealed record ControlInput(string Component, JsonElement State, int Width, int Height, string Common);

    static (FrameworkElement, string[]) Build(string comp, JsonElement s, int w, int h, string force)
    {
        string common = force == "hover" ? "PointerOver" : force == "pressed" ? "Pressed" : null;
        var input = new ControlInput(comp, s, w, h, common);
        var built = comp switch { "winui_button" or "winui_toggle" or "winui_check" or "winui_radio" => BuildInputs(input),
                             "winui_slider" or "winui_textbox" or "winui_combo" or "winui_number" => BuildFields(input),
                             "winui_menu" => BuildMenu(input),
                             "winui_nav" or "winui_list" => BuildItems(input),
                             "winui_scroll" or "winui_selector" => BuildIndicators(input),
                             "winui_tooltip" or "winui_infobar" or "winui_progress_bar" or "winui_progress_ring" => BuildFeedback(input),
                             "winui_card" or "winui_card_button" or "winui_expander" => BuildCards(input),
                             _ => ((FrameworkElement)null, (string[])null) };
        if (Flag(s, "focused") && built.Item1 != null)
            return (built.Item1, (built.Item2 ?? Array.Empty<string>()).Append("Focused").ToArray());
        return built;
    }

    static (FrameworkElement, string[]) BuildInputs(ControlInput input)
    {
        var (comp, s, w, h, common) = input;
        string[] one = common == null ? null : new[] { common };
        var left = HorizontalAlignment.Left;
        var mid = VerticalAlignment.Center;
        switch (comp) {
        case "winui_button":
            if (Flag(s, "subtle")) return (null, null);   // (no standalone subtle style in WinUI's resources)
            var b = new Button { Content = Str(s, "label"), Width = w, HorizontalAlignment = left, VerticalAlignment = mid };
            if (Flag(s, "accent_kind")) b.Style = (Style)Current.Resources["AccentButtonStyle"];
            return (b, one);
        case "winui_toggle": var t = new ToggleSwitch { IsOn = Flag(s, "checked"), OnContent = "On", OffContent = "Off", HorizontalAlignment = left, VerticalAlignment = mid }; return (t, one);
        case "winui_check": {
            var k = new CheckBox { Content = Str(s, "label", "Check box"), IsChecked = Flag(s, "checked"), HorizontalAlignment = left, VerticalAlignment = mid, MinWidth = 0 };
            return (k, common == null ? null : new[] { (Flag(s, "checked") ? "Checked" : "Unchecked") + common });
        }
        case "winui_radio":
            return (new RadioButton { Content = Str(s, "label", "Radio button"), IsChecked = Flag(s, "checked"), HorizontalAlignment = left, VerticalAlignment = mid, MinWidth = 0 }, one);
        default: throw new InvalidOperationException("Invalid native fixture group");
        }
    }

    static (FrameworkElement, string[]) BuildFields(ControlInput input)
    {
        var (comp, s, w, h, common) = input;
        string[] one = common == null ? null : new[] { common };
        var left = HorizontalAlignment.Left;
        var mid = VerticalAlignment.Center;
        switch (comp) {
        case "winui_slider": return (new Slider { Minimum = 0, Maximum = 100, Value = 100 * Num(s, "value", 0.5), Width = w, HorizontalAlignment = left, VerticalAlignment = mid }, one);
        case "winui_textbox":
            return (new TextBox { Text = Str(s, "text"), PlaceholderText = Str(s, "placeholder", "Placeholder text"), Width = w, HorizontalAlignment = left, VerticalAlignment = mid },
                    common == "PointerOver" ? one : null);
        case "winui_combo": {
            var cb = new ComboBox { Width = w, PlaceholderText = Str(s, "placeholder", "Pick an item"), HorizontalAlignment = left, VerticalAlignment = mid };
            var txt = Str(s, "text");
            if (txt != "") {
                cb.Items.Add(txt);
                cb.SelectedIndex = 0;
            }
            return (cb, one);
        }
        case "winui_number":
            return (new NumberBox { Value = Num(s, "value", 0), SpinButtonPlacementMode = NumberBoxSpinButtonPlacementMode.Inline, Width = w, HorizontalAlignment = left, VerticalAlignment = mid },
                    common == "PointerOver" ? one : null);
        default: throw new InvalidOperationException("Invalid native fixture group");
        }
    }

    static (FrameworkElement, string[]) BuildItems(ControlInput input)
    {
        var (comp, s, w, h, common) = input;
        string[] one = common == null ? null : new[] { common };
        var left = HorizontalAlignment.Left;
        var mid = VerticalAlignment.Center;
        switch (comp) {
        case "winui_nav": {
            var nv = new NavigationView { PaneDisplayMode = NavigationViewPaneDisplayMode.Left,
                                          IsSettingsVisible = false,
                                          IsBackButtonVisible = NavigationViewBackButtonVisible.Collapsed,
                                          IsPaneToggleButtonVisible = false,
                                          OpenPaneLength = w,
                                          IsPaneOpen = true,
                                          IsTitleBarAutoPaddingEnabled = false,
                                          HorizontalAlignment = left,
                                          VerticalAlignment = VerticalAlignment.Top,
                                          Height = 400 };
            var it = new NavigationViewItem { Content = Str(s, "label") };
            nv.MenuItems.Add(it);
            if (Flag(s, "selected")) nv.SelectedItem = it;
            return (nv, common == null ? null : new[] { Flag(s, "selected") ? common + "Selected" : common });
        }
        case "winui_list": {
            var lv = new ListView { Width = w, Height = 400, HorizontalAlignment = left, VerticalAlignment = VerticalAlignment.Top, SelectionMode = ListViewSelectionMode.Single };
            var g = new Grid();
            g.Children.Add(new TextBlock { Text = Str(s, "label"), VerticalAlignment = mid });
            // (its detail in TextFillColorSecondary of its own theme - not the app's)
            if (Str(s, "detail") != "")
                g.Children.Add(new TextBlock { Text = Str(s, "detail"), FontSize = 12,
                                               Foreground = new SolidColorBrush(Flag(s, "dark") ? Windows.UI.Color.FromArgb(0xc5, 255, 255, 255) : Windows.UI.Color.FromArgb(0x9e, 0, 0, 0)),
                                               HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = mid });
            var li = new ListViewItem { Content = g, HorizontalContentAlignment = HorizontalAlignment.Stretch };
            lv.Items.Add(li);
            if (Flag(s, "selected")) lv.SelectedIndex = 0;
            return (lv, common == null ? null : new[] { Flag(s, "selected") ? common + "Selected" : common });
        }
        default: throw new InvalidOperationException("Invalid native fixture group");
        }
    }

    static (FrameworkElement, string[]) BuildIndicators(ControlInput input)
    {
        var (comp, s, w, h, common) = input;
        string[] one = common == null ? null : new[] { common };
        var left = HorizontalAlignment.Left;
        var mid = VerticalAlignment.Center;
        switch (comp) {
        case "winui_scroll": {
            var sb = new ScrollBar { Orientation = Orientation.Vertical,
                                     Minimum = 0,
                                     Maximum = 70,
                                     ViewportSize = 30,
                                     Value = 70 * Num(s, "pos", 0),
                                     IndicatorMode = ScrollingIndicatorMode.MouseIndicator,
                                     Height = h,
                                     HorizontalAlignment = HorizontalAlignment.Right,
                                     VerticalAlignment = VerticalAlignment.Top };
            bool open = Flag(s, "expanded") || common != null;
            return (sb, new[] { "MouseIndicator", open ? "Expanded" : "Collapsed" }.Concat(one ?? Array.Empty<string>()).ToArray());
        }
        case "winui_selector": {
            var sb = new SelectorBar { HorizontalAlignment = left, VerticalAlignment = mid };
            if (s.TryGetProperty("items", out var its))
                foreach (var it in its.EnumerateArray()) sb.Items.Add(new SelectorBarItem { Text = Str(it, "label") });
            int sel = (int)Num(s, "selected", 0);
            if (sel >= 0 && sel < sb.Items.Count) sb.SelectedItem = sb.Items[sel];
            return (sb, null);
        }
        default: throw new InvalidOperationException("Invalid native fixture group");
        }
    }

    static (FrameworkElement, string[]) BuildFeedback(ControlInput input)
    {
        var (comp, s, w, h, common) = input;
        string[] one = common == null ? null : new[] { common };
        var left = HorizontalAlignment.Left;
        var mid = VerticalAlignment.Center;
        switch (comp) {
        case "winui_tooltip": return (new ToolTip { Content = Str(s, "text"), HorizontalAlignment = left, VerticalAlignment = VerticalAlignment.Top, Margin = new Thickness(8, 4, 0, 0) }, null);
        case "winui_infobar":
            return (new InfoBar {
                Title = Str(s, "title"), Message = Str(s, "message"), IsOpen = true, IsClosable = !s.TryGetProperty("closable", out var cl2) || cl2.ValueKind != JsonValueKind.False, Width = w,
                HorizontalAlignment = left, VerticalAlignment = mid, Severity = Str(s, "severity") switch
                {
                    "success" => InfoBarSeverity.Success, "warning" => InfoBarSeverity.Warning, "error" => InfoBarSeverity.Error,
                    _ => InfoBarSeverity.Informational
                }
            }, null);
        case "winui_progress_bar":
            return (new ProgressBar { Value = 100 * Num(s, "value", 0.5), Maximum = 100, Width = w, HorizontalAlignment = left, VerticalAlignment = mid, ShowPaused = Flag(s, "paused"),
                                      ShowError = Flag(s, "error") },
                    null);
        case "winui_progress_ring":
            return (new ProgressRing { IsIndeterminate = false, Value = 100 * Num(s, "value", 0.5), Maximum = 100, Width = Num(s, "size", 32), Height = Num(s, "size", 32), HorizontalAlignment = left,
                                       VerticalAlignment = mid },
                    null);
        default: throw new InvalidOperationException("Invalid native fixture group");
        }
    }

    // The real presenter and items can be laid out without opening a Popup.
    // Placement, focus and acrylic remain explicitly outside this sample.
    static (FrameworkElement, string[]) BuildMenu(ControlInput input)
    {
        var (comp, s, w, h, common) = input;
        var presenter = new MenuFlyoutPresenter {
            Width = w - 32, HorizontalAlignment = HorizontalAlignment.Left,
            VerticalAlignment = VerticalAlignment.Top, Margin = new Thickness(16, 8, 0, 0)
        };
        foreach (var row in s.GetProperty("items").EnumerateArray()) {
            MenuFlyoutItemBase item = Flag(row, "checked") ?
                new ToggleMenuFlyoutItem { Text = Str(row, "label"), IsChecked = true } :
                new MenuFlyoutItem { Text = Str(row, "label") };
            item.IsEnabled = !Flag(row, "disabled") && !Flag(s, "disabled");
            presenter.Items.Add(item);
        }
        return (presenter, common == null ? null : new[] { common });
    }

    static (FrameworkElement, string[]) BuildCards(ControlInput input)
    {
        var comp = input.Component;
        var s = input.State;
        var w = input.Width;
        switch (comp) {
        case "winui_card":
        case "winui_card_button":
        case "winui_expander": return (Card(s, w, comp == "winui_expander", comp == "winui_card_button"), null);
        default: throw new InvalidOperationException("Invalid native fixture group");
        }
    }
}
