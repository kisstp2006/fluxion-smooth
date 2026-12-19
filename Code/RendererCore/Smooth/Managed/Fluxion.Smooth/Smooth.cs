// SPDX-License-Identifier: MIT OR Apache-2.0
using System.Numerics;
using System.Runtime.InteropServices;
using System.Text;

namespace Fluxion.Smooth;

/// <summary>Sub-pixel offsets for a projection, frame by frame: <see cref="Length"/> frames before they come
/// round again.</summary>
[StructLayout(LayoutKind.Sequential)]
public readonly record struct Jitter(uint Length)
{
    /// <summary>Eight frames: what most engines take.</summary>
    public static Jitter Default => new(8);

    /// <summary>For a picture gathered <paramref name="ratio"/> times as large across as it is drawn: eight
    /// frames times the ratio squared, from eight to sixty-four.</summary>
    public static Jitter Upscaling(float ratio) => Native.Upscaling(ratio);

    /// <summary>The <paramref name="index"/>th number of the Halton sequence in <paramref name="base"/>.</summary>
    public static float Halton(uint index, uint @base) => Native.Halton(index, @base);

    /// <summary>Frame <paramref name="frame"/>'s offset in pixels, each from minus a half to a half.</summary>
    public Vector2 Offset(ulong frame) => Native.Offset(this, frame);

    /// <summary><paramref name="projection"/> moved by that offset on a target <paramref name="width"/> by
    /// <paramref name="height"/> pixels.</summary>
    public Matrix4x4 Apply(Matrix4x4 projection, ulong frame, float width, float height) =>
        Native.Apply(this, projection, frame, width, height);
}

/// <summary>Interleaved gradient noise and blue noise, moved on frame by frame.</summary>
public static unsafe class Noise
{
    /// <summary>How many pixels across the blue noise is.</summary>
    public const int Size = 64;
    /// <summary>What a value is moved on by each frame: the golden ratio's fraction.</summary>
    public const float Golden = 0.61803398875f;

    private static readonly byte* blue = (byte*)NativeLibrary.GetExport(
        NativeLibrary.Load(Native.Library, typeof(Noise).Assembly, null), "fx_smooth_blue_noise");

    /// <summary>The blue noise: 64 by 64 bytes, row by row (void-and-cluster).</summary>
    public static ReadOnlySpan<byte> Blue => new(blue, Size * Size);

    /// <summary>Interleaved gradient noise at a pixel's whole coordinates, moved on by <paramref name="frame"/>.</summary>
    public static float Ign(float x, float y, float frame) => Native.Ign(x, y, frame);

    /// <summary>The blue noise at a pixel, moved on by <paramref name="frame"/> by the golden ratio.</summary>
    public static float BlueAt(uint x, uint y, ulong frame) => Native.BlueAt(x, y, frame);

    /// <summary>Blue noise <paramref name="side"/> pixels across, made by void-and-cluster from <paramref name="seed"/>.</summary>
    public static byte[] MakeBlue(uint side, ulong seed)
    {
        var made = new byte[side * side];
        fixed (byte* output = made) SmoothException.ThrowIfFailed(Native.MakeBlueNoise(side, seed, output));
        return made;
    }
}

/// <summary>The shader parts, in Fluxion Shader's language: every name in them begins with <c>smooth</c>.
/// The made ones take the program's own textures, so it keeps its slots (see fluxion_smooth.h).</summary>
public static unsafe class ShaderParts
{
    private delegate nuint Maker(byte* output, nuint capacity);

    private static string Made(Maker make)
    {
        var length = make(null, 0);
        var bytes = new byte[length + 1];
        fixed (byte* output = bytes) make(output, (nuint)bytes.Length);
        return Encoding.UTF8.GetString(bytes, 0, (int)length);
    }

    /// <summary>The part's source; null for an unknown part.</summary>
    public static string? Source(ShaderPart part) => Marshal.PtrToStringUTF8((nint)Native.PartSource(part));

    /// <summary><c>vec4 name(vec2 uv, vec2 size)</c>: <paramref name="texture"/> through a Catmull-Rom spline.</summary>
    public static string CatmullRom(string name, string texture) => Made((o, c) => Native.CatmullRom(name, texture, o, c));

    /// <summary><c>vec4 name(vec2 uv, vec2 low_size, float depth)</c>: a lower-size effect brought up by depth.</summary>
    public static string Upsample(string name, string low, string lowDepth) => Made((o, c) => Native.Upsample(name, low, lowDepth, o, c));

    /// <summary><c>vec4 name(vec2 uv, vec2 size, vec2 jitter, float blend)</c>: temporal antialiasing's resolve.</summary>
    public static string Resolve(string name, string current, string history, string motion, string depth, string channel) =>
        Made((o, c) => Native.Resolve(name, current, history, motion, depth, channel, o, c));

    /// <summary><c>vec4 name(vec2 uv, vec2 size, vec2 low_size, vec2 jitter, float blend)</c>: temporal upscaling.</summary>
    public static string Upscale(string name, string current, string history, string motion, string depth, string channel) =>
        Made((o, c) => Native.Upscale(name, current, history, motion, depth, channel, o, c));

    /// <summary><c>vec4 name(vec2 uv, vec2 size, float blend)</c>: an effect's noisy picture gathered over time.</summary>
    public static string Gather(string name, string current, string history, string motion) =>
        Made((o, c) => Native.Gather(name, current, history, motion, o, c));

    /// <summary><c>vec4 name(vec2 uv, vec2 size, float spacing, vec4 sharpness)</c>: one edge-aware à-trous pass.</summary>
    public static string AtrousPass(string name, string color, string depth, string channel, string normal) =>
        Made((o, c) => Native.AtrousPass(name, color, depth, channel, normal, o, c));
}
