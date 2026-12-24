# Fluxion Smooth

What makes every soft edge in a renderer smooth: the pieces that temporal antialiasing, soft shadows, volumetric fog and volumetric clouds share.

Each effect takes a few samples and spreads them well. What is left of their error is gathered over frames and blurred away, rather than shown as grain or bands. Part of [Fluxion](https://github.com/kisstp2006/fluxion-engine): a C core with a C ABI, a C3 module and a C# layer. Its shader parts are in [Fluxion Shader](https://github.com/kisstp2006/fluxion-shader)'s language and run on every backend it writes (Vulkan, Direct3D 11 and 12, OpenGL, WebGL), with fragment passes only.

## Pieces

| | What it is |
| --- | --- |
| Jitter | Where in its pixel each frame is drawn from: the Halton sequence in bases two and three, and a projection moved by it (`fx_smooth_jitter_apply`). |
| Noise | Two kinds of noise, both moved on every frame. **Interleaved gradient noise** (Jimenez 2014) is a formula with no texture. **Blue noise** is a 64 × 64 texture made by void-and-cluster and moved on by the golden ratio, so each pixel's values over time are spread evenly too. |
| Tracker | What each view saw last frame: last frame's view and projection, how many frames it has gathered, and whether that still holds. A gathering starts again for a new view, a new size or a cut. |
| Histories | Each view's pictures kept from frame to frame, two of each, swapped every frame, made and let go of through the caller's texture functions. `fluxion_smooth_rhi.h` gives them for [Fluxion RHI](https://github.com/kisstp2006/fluxion-rhi), header only, so the library links no GPU. |
| Shader parts | Noise, reprojection, YCoCg and variance clipping, Catmull-Rom reading, edge-aware weights, depth-aware upsampling, an effect's own gathering, temporal antialiasing's resolve, temporal upscaling and an à-trous pass. |

```c
#include "fluxion_smooth_rhi.h"

fx_smooth_tracker *views = fx_smooth_tracker_create();
fx_smooth_textures made = fx_smooth_rhi_textures(device);
fx_smooth_histories *pictures = fx_smooth_histories_create(&made);

fx_smooth_tracker_begin_frame(views);
uint64_t frame = fx_smooth_tracker_frame(views);
fx_math_mat4 drawn = fx_smooth_jitter_apply(FX_SMOOTH_JITTER_DEFAULT, projection, frame, width, height);
fx_smooth_seen seen;
fx_smooth_tracker_see(views, camera, &view_projection, width, height, &seen);
fx_smooth_pair pair;
fx_smooth_histories_pair(pictures, (fx_smooth_key){ camera, 0 }, width, height, 0, FX_RHI_RGBA16_FLOAT, &pair);
float blend = fx_smooth_blend(0.1f, seen.frames); /* into the resolve's `blend` */
/* ... the passes ... */
fx_smooth_histories_end_frame(pictures);
```

A part that reads no texture comes from `fx_smooth_part_source`. A part that reads one is made for the textures the program names, so the program keeps its slots: `fx_smooth_resolve("taaResolve", "current", "history", "motion", "depth", "r", out, capacity)` writes `vec4 taaResolve(vec2 uv, vec2 size, vec2 jitter, float blend)`, and returns its length as `snprintf` does. Every name in a part begins with `smooth`.

## Smoother than it was

- **A fresh view averages its first frames.** `fx_smooth_blend(blend, frames)` is at least one in `frames`: after a cut or a new view, the history is the plain average of what it has, until that weight falls below the blend asked for. Before, the first frame's noise faded by only a tenth a frame. The error against the truth of a noisy picture gathered at a blend of 0.1, root mean square:

  | Frames after the cut | Blend alone | Ramped |
  | --- | --- | --- |
  | 2 | 0.263 | 0.206 |
  | 4 | 0.216 | 0.145 |
  | 8 | 0.151 | 0.104 |
  | 16 | 0.088 | 0.075 |
  | 32 | 0.067 | 0.066 |

- **A tighter clip.** `smoothClipBox` clips the history toward the mean into the variance box cut down to the neighbours' own lowest and highest values. The resolve, the upscale and the gathering use it, so less ghosting gets through where the variance box is wide (at an edge, in noise).
- **An à-trous pass** (`fx_smooth_atrous_pass`): the edge-aware 5 × 5 B3-spline filter, spread wider each pass, by depth, normal and brightness. A gathered effect can be blurred without blurring its edges.

Everything else gives the Zig library's answers to the bit: the Halton numbers, the offsets, the moved projections, both noises, the tracker, and the blue noise maker. The tests replay a trace of them that the Zig library wrote.

## Speed

Against the Zig library this replaced, on Windows on an 8-thread laptop, each case run in turn with the Zig one, at high priority, pinned to one core, seven to eleven times on each of two or three occasions (`zig build bench`, the same cases from the same seed). The times are the medians of the last occasion. The ratio is Zig's median over C's, lowest and highest occasion.

| Case | Zig | C | Zig / C |
| --- | --- | --- | --- |
| A projection jittered, 1024 frames | 10.1 µs | 7.4 µs | 1.23-1.36 |
| Upscaling offsets, 1024 frames | 8.7 µs | 7.1 µs | 1.22-1.26 |
| Halton in bases two and three, 4096 | 106 µs | 41 µs | 2.49-2.61 |
| Interleaved gradient noise, 64 × 64 | 7.8 µs | 7.7 µs | 0.97-1.04 |
| Blue noise read, 64 × 64 | 5.1 µs | 5.0 µs | 1.02-1.10 |
| The tracker, 8 views, 1024 frames | 156 µs | 124 µs | 0.94-1.29 |
| Blue noise made, 16 × 16 | 415 µs | 125 µs | 3.32-3.63 |
| Blue noise made, 32 × 32 | 6.5 ms | 1.43 ms | 4.19-4.56 |

**Not faster everywhere.** The two noises over a tile come out even. Each case adds its 4096 values into one float in order, and that chain of additions is the whole of its time, in Zig and in C alike. The tracker was slower on one occasion of three, with a spread as wide as the difference.

What made the rest faster: base two's Halton numbers are the index's bits mirrored, and base three's digits are scaled by a table of the powers of a third as the division rounds them. The blue noise maker keeps its energy in wrapped runs. The tracker finds its handful of views by a scan of their keys. The core is one unit compiled at `-O3`, and its small functions are inline in the header.

## Layout

| Folder | What is in it |
| --- | --- |
| `Code/RendererCore/Smooth/` | The C header (`fluxion_smooth.h`), the RHI adapter (`fluxion_smooth_rhi.h`), the C3 module (`C3/`) and the C# layer (`Managed/Fluxion.Smooth/`). |
| `Code/RendererCore/Smooth/Implementation/` | The core by topic - noise, tracker, histories, parts - compiled as one unit (`fluxion_smooth_unit.c`), and the blue noise (`fluxion_smooth_blue_noise.inl`). |
| `UnitTests/RendererCoreTest/Smooth/` | The C tests, the Zig trace replayed, every part compiled for every backend, and the C3 and C# tests. |
| `Data/UnitTests/Smooth/` | The trace the Zig library wrote. |
| `Tools/Bench/`, `Tools/BlueNoise/` | The benchmark, and the blue noise made again. |

## Build

```bash
zig build test                    # the C API, the Zig trace to the bit, the parts on every backend, wasm32 builds
zig build native                  # fluxion_smooth (shared) and fluxion_smooth_static
zig build test-c3 -Dc3c=<c3c>     # the C3 module
zig build test-managed            # the C# layer (.NET 10)
zig build blue-noise              # the blue noise made again, into the core
zig build bench [-- --out smooth.json]
```

[Fluxion Math](https://github.com/kisstp2006/fluxion-math) is compiled in, inline from its header. Fluxion Shader and Fluxion RHI are needed by the tests only.

The Zig API (`src/`) was replaced by this C core on 2026-12-08. A Zig program uses the C header (`@cImport` or `addTranslateC`). Versions up to 0.1 are the Zig library.

On an x86-64 computer it is built for processors with AVX2 and FMA (x86-64-v3),
whichever computer that is. `-Dcpu=` names another, `-Dcpu=native` its own; with
`-Dtarget=` alone it is the plainest of that kind.

## License

MIT OR Apache-2.0, at your option. See [LICENSE-MIT](LICENSE-MIT) and [LICENSE-APACHE](LICENSE-APACHE).
