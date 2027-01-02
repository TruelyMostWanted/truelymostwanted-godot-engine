using System;
using System.Collections.Generic;
using System.Globalization;
using System.Threading.Tasks;
using Godot;

/// <summary>A tour through a forest, then the same measurements in every browser.</summary>
public partial class Main : Node2D
{
    [Export] public SpriteSet Nature { get; set; } = null!;

    // Measures the time of the engine in each frame, the same way in every browser.
    // A page that has its own "bench" keeps it.
    private const string Bench = """
        if (typeof bench === "undefined") {
          const agent = navigator.userAgent, version = name => agent.match(new RegExp(name + "/([0-9.]+)"))?.[1];
          const name = ["Edg", "Firefox", "Chrome", "Version"].find(version);
          globalThis.bench = {
            browser: name ? ({ Edg: "Edge", Version: "Safari" }[name] ?? name) + " " + version(name) : "Browser",
            on: false, work: 0, frames: 0, start: 0,
            log(text) { console.log(text); }, shot() {}, done() {},
            begin() { this.on = true; this.work = this.frames = 0; this.start = performance.now(); },
            end(title, calls) {
              this.on = false;
              const fps = this.frames * 1000 / (performance.now() - this.start), work = this.work / Math.max(1, this.frames);
              const row = `${fps.toFixed(0).padStart(4)} fps  ${work.toFixed(2).padStart(6)} ms work  ${String(calls).padStart(5)} draw calls   ${title}`;
              console.log(row);
              return row;
            },
          };
          const original = window.requestAnimationFrame.bind(window);
          window.requestAnimationFrame = callback => original(time => {
            const start = performance.now();
            callback(time);
            if (bench.on) { bench.work += performance.now() - start; bench.frames++; }
          });
        }
        """;

    private static readonly Vector2 World = new(4000, 2250);
    private readonly Camera2D _camera = new();
    private readonly Label _title = new(), _table = new();
    private readonly Random _random = new(7);
    private readonly List<string> _rows = new();
    private Node2D? _stage;
    private Action<double>? _step;
    private double _settle = 1.0, _measure = 5.0;

    public override void _Ready()
    {
        AddChild(_camera);
        _camera.MakeCurrent();
        var layer = new CanvasLayer();
        var back = new ColorRect { Color = new Color(0, 0, 0, 0.72f), Size = new Vector2(760, 270), Position = new Vector2(12, 12) };
        _title.Position = new Vector2(14, 8);
        _title.AddThemeFontSizeOverride("font_size", 22);
        _table.Position = new Vector2(14, 44);
        _table.AddThemeFontSizeOverride("font_size", 15);
        back.AddChild(_title);
        back.AddChild(_table);
        layer.AddChild(back);
        AddChild(layer);
        _ = RunAsync();
    }

    public override void _Draw() => DrawRect(new Rect2(-400, -400, World + new Vector2(800, 800)), new Color("4b7a3a"));

    public override void _Process(double delta) => _step?.Invoke(Math.Min(delta, 0.1));

    private async Task RunAsync()
    {
        try
        {
            Js(Bench);
            string browser = Js("bench.browser");
            _table.Text = $"{browser}\n{System.Runtime.InteropServices.RuntimeInformation.FrameworkDescription}, SpriteLayer from C#";
            await Tour();
            _camera.Position = World / 2;
            _camera.Zoom = Vector2.One * 0.32f;
            await Measure("10,000 trees, SpriteLayer", () => Trees(10_000, layer: true));
            await Measure("10,000 trees, Sprite2D nodes", () => Trees(10_000, layer: false));
            await Measure("2,000 walking, SpriteLayer, C#", () => Army(2_000, gdScript: false));
            await Measure("2,000 walking, nodes, C#", () => Nodes(2_000));
            await Measure("10,000 walking, SpriteLayer, C#", () => Army(10_000, gdScript: false));
            await Measure("10,000 walking, SpriteLayer, GDScript", () => Army(10_000, gdScript: true));
            await Measure("10,000 walking, nodes, C#", () => Nodes(10_000));
            NewStage();
            _title.Text = "Done";
        }
        catch (Exception e)
        {
            GD.PrintErr("FAIL " + e);
            Js("bench.log('FAIL " + e.GetType().Name + "')");
        }
        Js("bench.done()");
    }

    private async Task Tour()
    {
        _title.Text = "Tour: 5,000 trees and 500 soldiers";
        NewStage();
        Trees(5_000, layer: true);
        Action<double> walk = Army(500, gdScript: false)!;
        double time = 0;
        _camera.Zoom = Vector2.One * 1.6f;
        _step = delta =>
        {
            time += delta;
            walk(delta);
            _camera.Position = new Vector2(600 + (float)time * 180, 1100 + 350 * (float)Math.Sin(time * 0.7));
            _camera.Zoom = Vector2.One * (1.6f - 0.5f * (float)Math.Sin(time * 0.5));
        };
        await Wait(5);
        Js("bench.shot('tour')");
        await Wait(5);
    }

    private async Task Measure(string name, Func<Action<double>?> build)
    {
        _title.Text = name;
        NewStage();
        _step = build();
        await Wait(_settle);
        Js("bench.begin()");
        await Wait(_measure / 2);
        double calls = Performance.GetMonitor(Performance.Monitor.RenderTotalDrawCallsInFrame);
        if (name.StartsWith("10,000 walking, SpriteLayer, C#")) Js("bench.shot('walking')");
        await Wait(_measure / 2);
        string row = Js($"bench.end('{name}', {calls.ToString(CultureInfo.InvariantCulture)})");
        _rows.Add(row);
        _table.Text = string.Join("\n", _rows);
        GD.Print("ROW " + row);
    }

    private void NewStage()
    {
        _step = null;
        _stage?.Free();
        _stage = new Node2D { YSortEnabled = true };
        AddChild(_stage);
    }

    private Vector2[] Places(int count)
    {
        var places = new Vector2[count];
        for (int i = 0; i < count; i++)
            places[i] = new Vector2(_random.Next((int)World.X), _random.Next((int)World.Y));
        return places;
    }

    private Action<double>? Trees(int count, bool layer)
    {
        Vector2[] places = Places(count);
        int oak = Nature.FindEntry("oak");
        if (layer)
        {
            var trees = new SpriteLayer { SpriteSet = Nature };
            _stage!.AddChild(trees);
            trees.PlacedSprites.AddSprites(places, oak);
            return null;
        }
        Texture2D texture = Nature.GetEntry(oak).Texture;
        foreach (Vector2 place in places)
            _stage!.AddChild(new Sprite2D { Texture = texture, Position = place, Centered = false, Offset = new Vector2(-16, -43) });
        return null;
    }

    private float[] Speeds(int count)
    {
        var speeds = new float[count];
        for (int i = 0; i < count; i++) speeds[i] = 30 + 40 * _random.NextSingle();
        return speeds;
    }

    private Action<double>? Army(int count, bool gdScript)
    {
        Vector2[] places = Places(count);
        float[] speeds = Speeds(count);
        var army = new SpriteLayer { SpriteSet = Nature };
        _stage!.AddChild(army);
        PlacedSprites sprites = army.PlacedSprites;
        int[] ids = sprites.AddSprites(places, Nature.FindEntry("soldier"));
        foreach (int id in ids) sprites.SetSpriteAnimation(id, "walk", -_random.NextSingle());
        if (gdScript)
        {
            var walker = (GodotObject)GD.Load<GDScript>("res://walker.gd").New();
            walker.Call("setup", sprites, ids, places, speeds);
            return delta => walker.Call("step", delta, World.X);
        }
        return delta =>
        {
            for (int i = 0; i < places.Length; i++)
            {
                places[i].X += speeds[i] * (float)delta;
                if (places[i].X > World.X) places[i].X -= World.X;
            }
            sprites.SetSpritePositions(ids, places);
        };
    }

    private Action<double>? Nodes(int count)
    {
        Vector2[] places = Places(count);
        float[] speeds = Speeds(count);
        SpriteFrames frames = Nature.GetEntry(Nature.FindEntry("soldier")).SpriteFrames;
        var nodes = new AnimatedSprite2D[count];
        for (int i = 0; i < count; i++)
        {
            nodes[i] = new AnimatedSprite2D { SpriteFrames = frames, Position = places[i], Centered = false, Offset = new Vector2(-12, -36) };
            _stage!.AddChild(nodes[i]);
            nodes[i].Play("walk");
        }
        return delta =>
        {
            for (int i = 0; i < places.Length; i++)
            {
                places[i].X += speeds[i] * (float)delta;
                if (places[i].X > World.X) places[i].X -= World.X;
                nodes[i].Position = places[i];
            }
        };
    }

    private async Task Wait(double seconds) => await ToSignal(GetTree().CreateTimer(seconds), SceneTreeTimer.SignalName.Timeout);

    private static string Js(string code) => OS.HasFeature("web") ? JavaScriptBridge.Eval(code, true).AsString() : "";
}
