// SPDX-License-Identifier: MIT OR Apache-2.0
using System.Numerics;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace Fluxion.Smooth;

/// <summary>The C core's API, as Code/RendererCore/Smooth/fluxion_smooth.h declares it. A Matrix4x4 is
/// fx_math_mat4 as it lies in memory: its rows are the C core's columns.</summary>
internal static unsafe partial class Native
{
    internal const string Library = "fluxion_smooth";
    internal const uint AbiVersion = 1;

    [LibraryImport(Library, EntryPoint = "fx_smooth_abi_version")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial uint AbiVersionOf();

    // ---- Jitter and noise

    [LibraryImport(Library, EntryPoint = "fx_smooth_halton")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial float Halton(uint index, uint @base);

    [LibraryImport(Library, EntryPoint = "fx_smooth_jitter_upscaling")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial Jitter Upscaling(float ratio);

    [LibraryImport(Library, EntryPoint = "fx_smooth_jitter_offset")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial Vector2 Offset(Jitter jitter, ulong frame);

    [LibraryImport(Library, EntryPoint = "fx_smooth_jitter_apply")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial Matrix4x4 Apply(Jitter jitter, Matrix4x4 projection, ulong frame, float width, float height);

    [LibraryImport(Library, EntryPoint = "fx_smooth_ign")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial float Ign(float x, float y, float frame);

    [LibraryImport(Library, EntryPoint = "fx_smooth_blue_at")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial float BlueAt(uint x, uint y, ulong frame);

    [LibraryImport(Library, EntryPoint = "fx_smooth_make_blue_noise")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial SmoothStatus MakeBlueNoise(uint side, ulong seed, byte* output);

    [LibraryImport(Library, EntryPoint = "fx_smooth_blend")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial float Blend(float blend, uint frames);

    // ---- The tracker

    [LibraryImport(Library, EntryPoint = "fx_smooth_tracker_create")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial void* TrackerCreate();

    [LibraryImport(Library, EntryPoint = "fx_smooth_tracker_destroy")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial void TrackerDestroy(void* tracker);

    [LibraryImport(Library, EntryPoint = "fx_smooth_tracker_begin_frame")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial void TrackerBeginFrame(void* tracker);

    [LibraryImport(Library, EntryPoint = "fx_smooth_tracker_frame")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial ulong TrackerFrame(void* tracker);

    [LibraryImport(Library, EntryPoint = "fx_smooth_tracker_see")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial byte TrackerSee(void* tracker, ulong key, Matrix4x4* viewProjection, uint width, uint height, Seen* output);

    [LibraryImport(Library, EntryPoint = "fx_smooth_tracker_cut")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial void TrackerCut(void* tracker, ulong key);

    [LibraryImport(Library, EntryPoint = "fx_smooth_tracker_knows")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial byte TrackerKnows(void* tracker, ulong key);

    // ---- Histories

    [LibraryImport(Library, EntryPoint = "fx_smooth_histories_create")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial void* HistoriesCreate(TextureFunctions* textures);

    [LibraryImport(Library, EntryPoint = "fx_smooth_histories_destroy")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial void HistoriesDestroy(void* histories);

    [LibraryImport(Library, EntryPoint = "fx_smooth_histories_pair")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial SmoothStatus HistoriesPair(void* histories, HistoryKey key, uint width, uint height, uint depth, uint format, HistoryPair* output);

    [LibraryImport(Library, EntryPoint = "fx_smooth_histories_end_frame")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial void HistoriesEndFrame(void* histories);

    [LibraryImport(Library, EntryPoint = "fx_smooth_histories_count")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial nuint HistoriesCount(void* histories);

    // ---- Shader parts

    [LibraryImport(Library, EntryPoint = "fx_smooth_part_source")]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial byte* PartSource(ShaderPart part);

    [LibraryImport(Library, EntryPoint = "fx_smooth_catmull_rom", StringMarshalling = StringMarshalling.Utf8)]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial nuint CatmullRom(string name, string texture, byte* output, nuint capacity);

    [LibraryImport(Library, EntryPoint = "fx_smooth_upsample", StringMarshalling = StringMarshalling.Utf8)]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial nuint Upsample(string name, string low, string lowDepth, byte* output, nuint capacity);

    [LibraryImport(Library, EntryPoint = "fx_smooth_resolve", StringMarshalling = StringMarshalling.Utf8)]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial nuint Resolve(string name, string current, string history, string motion, string depth, string channel, byte* output, nuint capacity);

    [LibraryImport(Library, EntryPoint = "fx_smooth_upscale", StringMarshalling = StringMarshalling.Utf8)]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial nuint Upscale(string name, string current, string history, string motion, string depth, string channel, byte* output, nuint capacity);

    [LibraryImport(Library, EntryPoint = "fx_smooth_gather", StringMarshalling = StringMarshalling.Utf8)]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial nuint Gather(string name, string current, string history, string motion, byte* output, nuint capacity);

    [LibraryImport(Library, EntryPoint = "fx_smooth_atrous_pass", StringMarshalling = StringMarshalling.Utf8)]
    [UnmanagedCallConv(CallConvs = [typeof(CallConvCdecl)])]
    internal static partial nuint AtrousPass(string name, string color, string depth, string channel, string normal, byte* output, nuint capacity);
}
