// SPDX-License-Identifier: MIT OR Apache-2.0
using System.Numerics;

namespace Fluxion.Smooth;

/// <summary>The views drawn frame by frame: which are fresh, how long each has gathered, and its last
/// view and projection.</summary>
public sealed unsafe class Tracker : IDisposable
{
    /// <summary>How many frames a view may go unseen before it is forgotten.</summary>
    public const uint ForgetAfter = 8;

    private void* core;

    /// <summary>The C ABI version the layer was written for.</summary>
    public static uint AbiVersion => Native.AbiVersion;

    public Tracker()
    {
        if (Native.AbiVersionOf() != Native.AbiVersion) throw new InvalidOperationException("fluxion_smooth's ABI is not this layer's");
        core = Native.TrackerCreate();
        if (core == null) throw new SmoothException(SmoothStatus.OutOfMemory);
    }

    private void* Core => core != null ? core : throw new ObjectDisposedException(nameof(Tracker));

    /// <summary>Counts up each frame from one: what noise and jitter move on by.</summary>
    public ulong Frame => Native.TrackerFrame(Core);

    /// <summary>A frame begins: the frame counted up, the views not seen lately forgotten.</summary>
    public void BeginFrame() => Native.TrackerBeginFrame(Core);

    /// <summary>View <paramref name="key"/> drawn this frame through <paramref name="viewProjection"/> into a
    /// picture <paramref name="width"/> by <paramref name="height"/>.</summary>
    public Seen See(ulong key, in Matrix4x4 viewProjection, uint width, uint height)
    {
        Seen seen;
        fixed (Matrix4x4* m = &viewProjection)
            if (Native.TrackerSee(Core, key, m, width, height, &seen) == 0) throw new SmoothException(SmoothStatus.OutOfMemory);
        return seen;
    }

    /// <summary>View <paramref name="key"/> cut away: what it gathered is let go of next frame.</summary>
    public void Cut(ulong key) => Native.TrackerCut(Core, key);

    /// <summary>Whether view <paramref name="key"/> is known now.</summary>
    public bool Knows(ulong key) => Native.TrackerKnows(Core, key) != 0;

    /// <summary>How much of a gathering this frame should make, for <paramref name="blend"/> asked and a view
    /// that has gathered <paramref name="frames"/> frames: at least one in <paramref name="frames"/>.</summary>
    public static float Blend(float blend, uint frames) => Native.Blend(blend, frames);

    public void Dispose()
    {
        if (core != null) Native.TrackerDestroy(core);
        core = null;
    }
}
