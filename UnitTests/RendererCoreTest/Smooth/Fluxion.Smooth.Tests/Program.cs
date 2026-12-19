// SPDX-License-Identifier: MIT OR Apache-2.0
// The C# layer against the C core: layouts, jitter, noise, the tracker, the
// histories on textures of the test's own, the shader parts, and the Zig
// library's trace replayed from C#. Run with `zig build test-managed`.
using System.Numerics;
using System.Runtime.CompilerServices;
using Fluxion.Smooth;

static class Program
{
    static int checks;

    static void Check(bool condition, string what)
    {
        checks++;
        if (!condition) throw new Exception("check failed: " + what);
    }

    static void Layouts()
    {
        Check(Tracker.AbiVersion == 1, "the ABI");
        Check(Unsafe.SizeOf<Seen>() == 72 && Unsafe.SizeOf<HistoryPair>() == 24, "seen and pair");
        Check(Unsafe.SizeOf<TextureDesc>() == 20 && Unsafe.SizeOf<HistoryKey>() == 16 && Unsafe.SizeOf<Jitter>() == 4, "desc, key, jitter");
    }

    static void Jittering()
    {
        Check(Jitter.Halton(1, 2) == 0.5f && Jitter.Halton(3, 2) == 0.75f && Jitter.Halton(5, 0) == 0, "halton");
        var sixteen = new Jitter(16);
        Check(sixteen.Offset(3) == sixteen.Offset(19), "a cycle comes round");
        Check(Jitter.Upscaling(2).Length == 32 && Jitter.Upscaling(4).Length == 64, "upscaling");
        var moved = Jitter.Default.Apply(Matrix4x4.Identity, 2, 1280, 720);
        var o = Jitter.Default.Offset(2);
        Check(moved.M41 == 2 * o.X / 1280 && moved.M42 == 2 * o.Y / 720 && moved.M11 == 1, "apply moves the clip offset");
    }

    static void Noises()
    {
        Check(Noise.MakeBlue(64, 1).AsSpan().SequenceEqual(Noise.Blue), "the blue noise kept is the one made");
        try { Noise.MakeBlue(0, 1); Check(false, "side nought"); }
        catch (SmoothException e) { Check(e.Status == SmoothStatus.InvalidArgument, "side nought"); }
        var v = Noise.BlueAt(3, 70, 5);
        Check(v >= 0 && v < 1 && Noise.BlueAt(3, 6, 5) == v, "blue noise repeats");
        Check(Noise.Ign(4, 9, 2) != Noise.Ign(4, 9, 3), "ign moves on");
    }

    static void Tracking()
    {
        using var views = new Tracker();
        var a = Matrix4x4.Identity;
        var b = Matrix4x4.CreateTranslation(2, 0, 0);
        views.BeginFrame();
        var seen = views.See(7, a, 640, 480);
        Check(seen.Fresh && seen.Frames == 1 && seen.Previous == a && views.Frame == 1, "a new view");
        views.BeginFrame();
        seen = views.See(7, b, 640, 480);
        Check(!seen.Fresh && seen.Frames == 2 && seen.Previous == a, "a view gone on");
        views.Cut(7);
        views.BeginFrame();
        Check(views.See(7, b, 640, 480).Fresh, "a cut");
        for (var i = 0; i <= Tracker.ForgetAfter; i++) views.BeginFrame();
        Check(!views.Knows(7), "forgotten");
        Check(Tracker.Blend(0.1f, 1) == 1 && Tracker.Blend(0.1f, 4) == 0.25f && Tracker.Blend(0.1f, 40) == 0.1f, "blend ramps");
    }

    sealed class Made : ITextureMaker
    {
        public ulong Next;
        public int Alive;
        public bool Refuse;

        public bool Create(in TextureDesc desc, out ulong texture)
        {
            texture = Refuse ? 0 : ++Next;
            if (!Refuse) Alive++;
            return !Refuse;
        }

        public void Destroy(ulong texture) => Alive--;
    }

    static void Pictures()
    {
        var made = new Made();
        using (var pictures = new Histories(made))
        {
            var key = new HistoryKey(3, 0);
            var first = pictures.Pair(key, 64, 32, 0, 9);
            Check(first.Fresh && first.Previous != first.Next && made.Alive == 2, "a pair made");
            pictures.EndFrame();
            var second = pictures.Pair(key, 64, 32, 0, 9);
            Check(!second.Fresh && second.Previous == first.Next && second.Next == first.Previous, "swapped");
            made.Refuse = true;
            try { pictures.Pair(key, 16, 16, 0, 9); Check(false, "refused"); }
            catch (SmoothException e) { Check(e.Status == SmoothStatus.TextureFailed && pictures.Count == 0, "refused"); }
            made.Refuse = false;
            pictures.Pair(new HistoryKey(4, 1), 8, 8, 4, 9);
            Check(pictures.Count == 1 && made.Alive == 2, "a volume");
        }
        Check(made.Alive == 0, "every picture let go of");
    }

    static void Parts()
    {
        Check(ShaderParts.Source(ShaderPart.All)!.Contains("smoothClipBox") && ShaderParts.Source((ShaderPart)99) == null, "sources");
        Check(ShaderParts.AtrousPass("blur", "color", "depth", "r", "normals").Contains("vec4 blur(vec2 uv, vec2 size, float spacing"), "à-trous");
        Check(ShaderParts.Resolve("taa", "current", "history", "motion", "depth", "z").Contains("smoothClipBox"), "resolve");
        foreach (var made in new[] { ShaderParts.CatmullRom("h", "t"), ShaderParts.Upsample("u", "l", "d"),
                     ShaderParts.Upscale("s", "c", "h", "m", "d", "z"), ShaderParts.Gather("g", "c", "h", "m") })
            Check(made.Length > 100 && !made.Contains('@'), "made parts");
    }

    // ---- The Zig library's trace, the C core's own replay (smooth_trace.c) from C#

    static uint[] want = [];
    static int at;
    static string section = "";

    static void Put(uint w)
    {
        if (at >= want.Length || want[at] != w)
            throw new Exception($"trace: word {at} ({section}) is {w:x8}, the Zig library's {(at < want.Length ? want[at] : 0):x8}");
        at++;
        checks++;
    }

    static void F(float v) => Put(BitConverter.SingleToUInt32Bits(v));

    static void Mat(Matrix4x4 m)
    {
        foreach (var v in new[] { m.M11, m.M12, m.M13, m.M14, m.M21, m.M22, m.M23, m.M24, m.M31, m.M32, m.M33, m.M34, m.M41, m.M42, m.M43, m.M44 }) F(v);
    }

    static void Trace(string path)
    {
        var bytes = File.ReadAllBytes(path);
        want = new uint[bytes.Length / 4];
        Buffer.BlockCopy(bytes, 0, want, 0, want.Length * 4);

        section = "halton";
        foreach (var b in new uint[] { 2, 3, 5 })
            for (uint i = 0; i < 4096; i++) F(Jitter.Halton(i, b));
        foreach (var i in new uint[] { 0xFFFFFF, 0x1000000, 0x1234567, 0xFFFFFFFF }) { F(Jitter.Halton(i, 2)); F(Jitter.Halton(i, 3)); }

        section = "upscaling";
        foreach (var r in new[] { -1f, 0, 0.5f, 1, 1.01f, 1.25f, 1.5f, 1.7f, 2, 2.5f, 2.83f, 3, 4, 10 }) Put(Jitter.Upscaling(r).Length);

        section = "offsets";
        foreach (var length in new uint[] { 0, 1, 2, 8, 16, 18, 32, 64 })
            for (ulong frame = 0; frame < 200; frame++) { var o = new Jitter(length).Offset(frame); F(o.X); F(o.Y); }

        // The projections moved are Fluxion Math's, which the C# layer does not carry: the C tests replay them.
        at += 6 * 5 * 20 * 16;

        section = "ign";
        foreach (var frame in new[] { 0f, 1, 7, 1000.5f, 123456 })
            for (var y = 0; y < 64; y++)
                for (var x = 0; x < 64; x++) F(Noise.Ign(x, y, frame));

        section = "blue";
        foreach (var frame in new ulong[] { 0, 1, 7, 4095, 4096, 123456789 })
            for (uint y = 0; y < 80; y++)
                for (uint x = 0; x < 80; x++) F(Noise.BlueAt(x, y, frame));

        section = "tracker";
        using (var tracker = new Tracker())
        {
            static Matrix4x4 Vp(uint view, uint frame) => Matrix4x4.CreateTranslation(view, frame, 1);
            void Told(Seen seen) { Mat(seen.Previous); Put(seen.Fresh ? 1u : 0); Put(seen.Frames); }
            for (uint frame = 0; frame < 300; frame++)
            {
                tracker.BeginFrame();
                if (frame % 37 == 0) tracker.Cut(5);
                if (frame % 50 == 3) tracker.Cut(99);
                for (uint view = 0; view < 8; view++)
                {
                    if (view == 6 && frame % 3 != 0) continue;
                    if (view == 7 && frame > 100 && frame < 120) continue;
                    Told(tracker.See(view, Vp(view, frame), view == 4 && frame % 60 > 30 ? 640u : 1920, 1080));
                }
                Told(tracker.See(0, Vp(100, frame), 1920, 1080));
                for (ulong k = 0; k < 10; k++) Put(tracker.Knows(k) ? 1u : 0);
            }
        }

        section = "blue noise made";
        foreach (var side in new uint[] { 4, 8, 16, 32 })
            foreach (var seed in new ulong[] { 1, 0x5eed })
                foreach (var b in Noise.MakeBlue(side, seed)) Put(b);

        if (at != want.Length) throw new Exception($"trace: {at} words replayed, the Zig library wrote {want.Length}");
    }

    static int Main(string[] args)
    {
        Layouts();
        Jittering();
        Noises();
        Tracking();
        Pictures();
        Parts();
        if (args.Length > 0) Trace(args[0]);
        else Console.WriteLine("no trace given: the Zig library's answers not replayed");
        Console.WriteLine($"fluxion-smooth C# layer: {checks} checks passed");
        return 0;
    }
}
