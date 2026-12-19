// SPDX-License-Identifier: MIT OR Apache-2.0
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace Fluxion.Smooth;

/// <summary>Every key's pair of history pictures, made through an <see cref="ITextureMaker"/>, swapped once
/// a frame and let go of when not asked for lately.</summary>
public sealed unsafe class Histories : IDisposable
{
    /// <summary>How many frames a pair may go unasked for before it is let go of.</summary>
    public const uint KeepFor = 3;

    private void* core;
    private GCHandle maker;

    public Histories(ITextureMaker textures)
    {
        maker = GCHandle.Alloc(textures);
        var functions = new TextureFunctions { User = (void*)GCHandle.ToIntPtr(maker), Create = &Create, Destroy = &Destroy };
        core = Native.HistoriesCreate(&functions);
        if (core == null)
        {
            maker.Free();
            throw new SmoothException(SmoothStatus.OutOfMemory);
        }
    }

    private void* Core => core != null ? core : throw new ObjectDisposedException(nameof(Histories));

    /// <summary>How many pairs are kept.</summary>
    public int Count => (int)Native.HistoriesCount(Core);

    /// <summary><paramref name="key"/>'s pair for a picture <paramref name="width"/> by <paramref name="height"/>
    /// (<paramref name="depth"/> slices of a volume, nought for a picture) of <paramref name="format"/>.</summary>
    public HistoryPair Pair(HistoryKey key, uint width, uint height, uint depth, uint format)
    {
        HistoryPair pair;
        SmoothException.ThrowIfFailed(Native.HistoriesPair(Core, key, width, height, depth, format, &pair));
        return pair;
    }

    /// <summary>The frame is over: the pairs not asked for lately let go of.</summary>
    public void EndFrame() => Native.HistoriesEndFrame(Core);

    public void Dispose()
    {
        if (core == null) return;
        Native.HistoriesDestroy(core);
        core = null;
        maker.Free();
    }

    private static ITextureMaker Maker(void* user) => (ITextureMaker)GCHandle.FromIntPtr((nint)user).Target!;

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static byte Create(void* user, TextureDesc* desc, ulong* output)
    {
        var made = Maker(user).Create(*desc, out var texture);
        *output = texture;
        return made ? (byte)1 : (byte)0;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void Destroy(void* user, ulong texture) => Maker(user).Destroy(texture);
}
