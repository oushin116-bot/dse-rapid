using System;
using System.IO;
using System.Runtime.InteropServices;
using LiquidGlassWinUI;
using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Microsoft.UI.Xaml.Shapes;
namespace Rt;

public partial class App : Application
{
    Window win;
    public App() => InitializeComponent();
    protected override void OnLaunched(LaunchActivatedEventArgs e) { win = new MainWindow(); win.Activate(); }
}

public sealed class MainWindow : Window
{
    [DllImport("core.dll")] static extern void rt_start();
    [DllImport("core.dll")] static extern void rt_stop();
    [DllImport("core.dll")] static extern int rt_get(int i);
    [DllImport("core.dll")] static extern void rt_set(int i, int v);
    [DllImport("core.dll")] static extern IntPtr rt_text(int i);

    static string Local(string n) => System.IO.Path.Combine(AppContext.BaseDirectory, n);
    readonly Image bg = new() { Stretch = Stretch.UniformToFill };
    readonly int[] cfg = { 1, 1, 0 };
    string bgPath = "";

    // 見た目はすべて LiquidGlassWinUI の本物のブラシ
    static Border Glass(UIElement child, double radius = 0.5) => new()
    {
        Child = child, Margin = new Thickness(8), Padding = new Thickness(14),
        Background = new LiquidGlassBrush { BlurAmount = 1.5, RefThickness = 30, ShapeRadius = radius }
    };
    static TextBlock Label(string s = "") => new() { Text = s, HorizontalAlignment = HorizontalAlignment.Center, Foreground = new SolidColorBrush(Colors.White) };
    static Border GlassButton(string s, Action click)
    {
        var b = new Button { Content = Label(s), Background = new SolidColorBrush(Colors.Transparent), BorderThickness = new Thickness(0), HorizontalAlignment = HorizontalAlignment.Stretch };
        b.Click += (_, _) => click();
        var g = Glass(b, 0.9); g.Padding = new Thickness(2); return g;
    }

    public MainWindow()
    {
        Title = "DualSense ラピッドトリガー";
        AppWindow.Resize(new Windows.Graphics.SizeInt32(560, 900));
        Load();

        var panel = new StackPanel { Margin = new Thickness(16) };
        var status = Label(); status.TextWrapping = TextWrapping.Wrap;
        panel.Children.Add(Glass(status));

        var gauges = new Grid { ColumnDefinitions = { new ColumnDefinition(), new ColumnDefinition() } };
        var fill = new Rectangle[2]; var text = new TextBlock[2];
        for (int i = 0; i < 2; i++)
        {
            fill[i] = new Rectangle { VerticalAlignment = VerticalAlignment.Bottom, Height = 0, RadiusX = 20, RadiusY = 20, Opacity = 0.65 };
            var track = new Grid { Height = 260, Width = 90 }; track.Children.Add(fill[i]);
            var col = new StackPanel(); text[i] = Label(); col.Children.Add(track); col.Children.Add(text[i]);
            var card = Glass(col, 0.3); Grid.SetColumn(card, i); gauges.Children.Add(card);
        }
        panel.Children.Add(gauges);

        string[] names = { "もう一度ONになる踏み込み量", "OFFになる戻し量", "反応し始める位置" };
        for (int i = 0; i < 3; i++)
        {
            int k = i;
            var title = Label($"{names[k]}: {cfg[k]}");
            var slider = new Slider { Minimum = k < 2 ? 1 : 0, Maximum = k < 2 ? 50 : 90, Value = cfg[k] };
            slider.ValueChanged += (_, a) => { cfg[k] = (int)a.NewValue; rt_set(k, cfg[k]); title.Text = $"{names[k]}: {cfg[k]}"; Save(); };
            rt_set(k, cfg[k]);
            panel.Children.Add(Glass(new StackPanel { Children = { title, slider } }, 0.4));
        }
        panel.Children.Add(GlassButton("背景画像を選ぶ", Pick));
        panel.Children.Add(GlassButton("背景を消す", () => SetBackground("")));

        var root = new Grid { RequestedTheme = ElementTheme.Dark, Background = new SolidColorBrush(Colors.MidnightBlue) };
        root.Children.Add(bg);
        root.Children.Add(new ScrollViewer { Content = panel });
        Content = root;
        SetBackground(bgPath);

        var timer = DispatcherQueue.CreateTimer();
        timer.Interval = TimeSpan.FromMilliseconds(16);
        timer.Tick += (_, _) =>
        {
            status.Text = Marshal.PtrToStringUni(rt_text(0)) + "\n" + Marshal.PtrToStringUni(rt_text(1));
            for (int i = 0; i < 2; i++)
            {
                int v = rt_get(i); bool on = rt_get(i + 2) != 0;
                fill[i].Height = v * 2.6;
                fill[i].Fill = new SolidColorBrush(on ? Colors.SpringGreen : Colors.SkyBlue);
                text[i].Text = $"{(i == 0 ? "L2" : "R2")}  {v}  {(on ? "ON" : "OFF")}";
            }
        };
        timer.Start();
        rt_start();
        Closed += (_, _) => { timer.Stop(); rt_stop(); };
    }

    async void Pick()
    {
        var p = new Microsoft.Windows.Storage.Pickers.FileOpenPicker(AppWindow.Id);
        foreach (var x in new[] { ".png", ".jpg", ".jpeg", ".bmp" }) p.FileTypeFilter.Add(x);
        var f = await p.PickSingleFileAsync();
        if (f != null) SetBackground(f.Path);
    }
    void SetBackground(string path)
    {
        bgPath = File.Exists(path) ? path : "";
        bg.Source = bgPath == "" ? null : new BitmapImage(new Uri(bgPath));
        Save();
    }
    void Load()
    {
        try
        {
            var l = File.ReadAllLines(Local("settings.txt"));
            for (int i = 0; i < 3; i++) cfg[i] = int.Parse(l[i]);
            bgPath = l[3];
        }
        catch { }
    }
    void Save()
    {
        try { File.WriteAllLines(Local("settings.txt"), new[] { $"{cfg[0]}", $"{cfg[1]}", $"{cfg[2]}", bgPath }); } catch { }
    }
}
