// SPDX-License-Identifier: MIT OR Apache-2.0
using System.Numerics;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

// Every struct here crosses into the C core as it lies in memory: a bool is the C core's one byte.
[assembly: DisableRuntimeMarshalling]

namespace Fluxion.Smooth;

/// <summary>What a call into the C core reports. The numbers are the C ABI's.</summary>
public enum SmoothStatus
{
    /// <summary>It worked.</summary>
    Ok = 0,
    /// <summary>Memory could not be had.</summary>
    OutOfMemory = 1,
    /// <summary>The texture maker said no.</summary>
    TextureFailed = 2,
    /// <summary>Anything else that cannot be.</summary>
    InvalidArgument = 3,
}

/// <summary>A call into the C core failed.</summary>
public sealed class SmoothException(SmoothStatus status) : Exception(status switch
{
    SmoothStatus.OutOfMemory => "out of memory",
    SmoothStatus.TextureFailed => "the texture maker said no",
    SmoothStatus.InvalidArgument => "an invalid argument",
    _ => $"fluxion_smooth status {(int)status}",
})
{
    /// <summary>The C core's status.</summary>
    public SmoothStatus Status { get; } = status;

    internal static void ThrowIfFailed(SmoothStatus status)
    {
        if (status != SmoothStatus.Ok) throw new SmoothException(status);
    }
}

/// <summary>What a view is told as a frame draws it.</summary>
[StructLayout(LayoutKind.Sequential)]
public readonly struct Seen
{
    /// <summary>Last frame's view and projection; this frame's for a fresh view.</summary>
    public readonly Matrix4x4 Previous;
    /// <summary>How many frames in a row it has gathered, this one counted.</summary>
    public readonly uint Frames;
    private readonly byte fresh;
    /// <summary>What it gathered does not hold: start again.</summary>
    public bool Fresh => fresh != 0;
}

/// <summary>A history picture to make: <see cref="Depth"/> slices of a volume, nought for a picture;
/// <see cref="Format"/> as the caller gave it; <see cref="Which"/> of the pair, nought or one.</summary>
[StructLayout(LayoutKind.Sequential)]
public readonly record struct TextureDesc(uint Width, uint Height, uint Depth, uint Format, uint Which);

/// <summary>Which picture of which view: a view keeps one a slot (its colour, its fog, its clouds).</summary>
[StructLayout(LayoutKind.Sequential)]
public readonly record struct HistoryKey(ulong View, uint Slot);

/// <summary>A key's two pictures this frame, as the caller's texture handles.</summary>
[StructLayout(LayoutKind.Sequential)]
public readonly struct HistoryPair
{
    /// <summary>What was gathered up to last frame.</summary>
    public readonly ulong Previous;
    /// <summary>What this frame gathers into.</summary>
    public readonly ulong Next;
    private readonly byte fresh;
    /// <summary>Made this frame: <see cref="Previous"/> holds nothing yet.</summary>
    public bool Fresh => fresh != 0;
}

/// <summary>How the histories' pictures are made and let go of: a texture is the caller's handle, never nought.</summary>
public interface ITextureMaker
{
    /// <summary>The texture made, or false.</summary>
    bool Create(in TextureDesc desc, out ulong texture);
    /// <summary>A texture let go of.</summary>
    void Destroy(ulong texture);
}

[StructLayout(LayoutKind.Sequential)]
internal unsafe struct TextureFunctions
{
    public void* User;
    public delegate* unmanaged[Cdecl]<void*, TextureDesc*, ulong*, byte> Create;
    public delegate* unmanaged[Cdecl]<void*, ulong, void> Destroy;
}

/// <summary>The parts of the shader library that read no texture.</summary>
public enum ShaderPart
{
    /// <summary>smoothIgn, smoothGolden.</summary>
    Noise = 0,
    /// <summary>smoothPreviousNdc, smoothNdcToUv, smoothOnScreen.</summary>
    Reproject = 1,
    /// <summary>smoothToYCoCg, smoothFromYCoCg, smoothClip, smoothClipBox, smoothLumaWeight.</summary>
    Clip = 2,
    /// <summary>smoothDepthWeight, smoothNormalWeight, smoothLuminanceWeight, smoothAtrous.</summary>
    Filter = 3,
    /// <summary>All four, in that order.</summary>
    All = 4,
}
