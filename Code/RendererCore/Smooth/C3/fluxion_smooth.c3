// SPDX-License-Identifier: MIT OR Apache-2.0
<*
 Fluxion Smooth for C3: jitter, noise, the history tracker and pairs, and the
 shader parts of temporal smoothing, through its C core (../fluxion_smooth.h).
 Link the static library (`zig build native` -> zig-out/lib/
 fluxion_smooth_static.lib or libfluxion_smooth_static.a) or the shared one.

 ```c3
 import fluxion::smooth;

 smooth::Tracker views = smooth::create_tracker()!;
 defer views.destroy();
 views.begin_frame();
 smooth::Mat4 jittered = smooth::DEFAULT_JITTER.apply(projection, views.frame(), 1920, 1080);
 smooth::Seen seen = views.see(camera, &view_projection, 1920, 1080)!;
 float blend = smooth::blend(0.1f, seen.frames);
 ```
*>
module fluxion::smooth;

// ------------------------------------------------------------------- C ABI

const uint ABI_VERSION = 1;

<* Laid out as fluxion_math's fx_math_vec2 and fx_math_mat4 (columns). *>
struct Vec2 { float x, y; }
struct Mat4 { float[4][4] cols; }

constset Status : inline CInt
{
	OK = 0, OUT_OF_MEMORY, TEXTURE_FAILED, INVALID_ARGUMENT,
}

excuse OUT_OF_MEMORY, TEXTURE_FAILED, INVALID_ARGUMENT, ABI_MISMATCH, TOO_SMALL;

fn void? check(Status status)
{
	switch (status)
	{
		case Status.OK: return;
		case Status.OUT_OF_MEMORY: return OUT_OF_MEMORY~;
		case Status.TEXTURE_FAILED: return TEXTURE_FAILED~;
		default: return INVALID_ARGUMENT~;
	}
}

extern fn uint abi_version() @cname("fx_smooth_abi_version");

// ------------------------------------------------------------------- Jitter

<* The `index`th number of the Halton sequence in `base`, from nought to one. *>
extern fn float halton(uint index, uint base) @cname("fx_smooth_halton");

<* How many frames before the offsets come round again. *>
struct Jitter { uint length; }
const Jitter DEFAULT_JITTER = { 8 };

<* Eight frames times `ratio` squared, from eight to sixty-four. *>
extern fn Jitter upscaling(float ratio) @cname("fx_smooth_jitter_upscaling");
<* Frame `frame`'s offset in pixels, each from minus a half to a half. *>
extern fn Vec2 Jitter.offset(self, ulong frame) @cname("fx_smooth_jitter_offset");
<* `projection` moved by that offset on a target `width` by `height` pixels. *>
extern fn Mat4 Jitter.apply(self, Mat4 projection, ulong frame, float width, float height) @cname("fx_smooth_jitter_apply");

// ------------------------------------------------------------------- Noise

const uint NOISE_SIZE = 64;
const float GOLDEN = 0.61803398875f;

<* 64 by 64 bytes, row by row: void-and-cluster blue noise. *>
extern char[NOISE_SIZE * NOISE_SIZE] blue_noise @cname("fx_smooth_blue_noise");

<* Interleaved gradient noise at a pixel, moved on by `frame`: nought to one. *>
extern fn float ign(float x, float y, float frame) @cname("fx_smooth_ign");
<* The blue noise at a pixel, moved on by `frame` by the golden ratio. *>
extern fn float blue_at(uint x, uint y, ulong frame) @cname("fx_smooth_blue_at");

extern fn Status fx_smooth_make_blue_noise(uint side, ulong seed, char* out);
<* Blue noise `side` pixels across from `seed`, into `out` (side * side bytes). *>
fn void? make_blue_noise(uint side, ulong seed, char[] out)
{
	if ((ulong)side * side > out.len) return TOO_SMALL~;
	check(fx_smooth_make_blue_noise(side, seed, out.ptr))!;
}

// ------------------------------------------------------------------- Tracker

const uint FORGET_AFTER = 8;

struct Seen
{
	<* Last frame's view and projection; this frame's for a fresh view. *>
	Mat4 previous;
	<* How many frames in a row it has gathered, this one counted. *>
	uint frames;
	<* What it gathered does not hold: start again. *>
	bool fresh;
}

<* The views drawn frame by frame. Make one with `create_tracker`. *>
typedef Tracker = void*;

extern fn Tracker fx_smooth_tracker_create();
extern fn bool fx_smooth_tracker_see(Tracker t, ulong key, Mat4* view_projection, uint width, uint height, Seen* out);

fn Tracker? create_tracker()
{
	if (abi_version() != ABI_VERSION) return ABI_MISMATCH~;
	Tracker t = fx_smooth_tracker_create();
	return t ? t : OUT_OF_MEMORY~;
}

extern fn void Tracker.destroy(self) @cname("fx_smooth_tracker_destroy");
extern fn void Tracker.begin_frame(self) @cname("fx_smooth_tracker_begin_frame");
extern fn ulong Tracker.frame(self) @cname("fx_smooth_tracker_frame");
extern fn void Tracker.cut(self, ulong key) @cname("fx_smooth_tracker_cut");
extern fn bool Tracker.knows(self, ulong key) @cname("fx_smooth_tracker_knows");

<* View `key` drawn this frame through `view_projection` into a picture `width` by `height`. *>
fn Seen? Tracker.see(self, ulong key, Mat4* view_projection, uint width, uint height)
{
	Seen s;
	if (!fx_smooth_tracker_see(self, key, view_projection, width, height, &s)) return OUT_OF_MEMORY~;
	return s;
}

<* How much of a gathering this frame should make: at least one in `frames`. *>
extern fn float blend(float blend, uint frames) @cname("fx_smooth_blend");

// ------------------------------------------------------------------- Histories

const uint KEEP_FOR = 3;

struct TextureDesc { uint width, height, depth, format, which; }
alias CreateTextureFn = fn bool(void* user, TextureDesc* desc, ulong* out);
alias DestroyTextureFn = fn void(void* user, ulong texture);
<* How the pictures are made and let go of: a texture is never nought. *>
struct Textures { void* user; CreateTextureFn create; DestroyTextureFn destroy; }
struct Key { ulong view; uint slot; }
struct Pair { ulong previous, next; bool fresh; }

<* Every key's pair of pictures. Make one with `create_histories`. *>
typedef Histories = void*;

extern fn Histories fx_smooth_histories_create(Textures* textures);
extern fn Status fx_smooth_histories_pair(Histories h, Key key, uint width, uint height, uint depth, uint format, Pair* out);

fn Histories? create_histories(Textures textures)
{
	if (abi_version() != ABI_VERSION) return ABI_MISMATCH~;
	Histories h = fx_smooth_histories_create(&textures);
	return h ? h : OUT_OF_MEMORY~;
}

extern fn void Histories.destroy(self) @cname("fx_smooth_histories_destroy");
extern fn void Histories.end_frame(self) @cname("fx_smooth_histories_end_frame");
extern fn usz Histories.count(self) @cname("fx_smooth_histories_count");

<* `key`'s pair for a picture `width` by `height` (`depth` slices; nought for a picture). *>
fn Pair? Histories.pair(self, Key key, uint width, uint height, uint depth, uint format)
{
	Pair p;
	check(fx_smooth_histories_pair(self, key, width, height, depth, format, &p))!;
	return p;
}

// ------------------------------------------------------------------- Shader parts

const CInt PART_NOISE = 0;
const CInt PART_REPROJECT = 1;
const CInt PART_CLIP = 2;
const CInt PART_FILTER = 3;
const CInt PART_ALL = 4;

<* The part's source; null for an unknown part. *>
extern fn ZString part_source(CInt part) @cname("fx_smooth_part_source");

extern fn usz fx_smooth_catmull_rom(ZString name, ZString texture, char* out, usz capacity);
extern fn usz fx_smooth_upsample(ZString name, ZString low, ZString low_depth, char* out, usz capacity);
extern fn usz fx_smooth_resolve(ZString name, ZString current, ZString history, ZString motion, ZString depth, ZString channel, char* out, usz capacity);
extern fn usz fx_smooth_upscale(ZString name, ZString current, ZString history, ZString motion, ZString depth, ZString channel, char* out, usz capacity);
extern fn usz fx_smooth_gather(ZString name, ZString current, ZString history, ZString motion, char* out, usz capacity);
extern fn usz fx_smooth_atrous_pass(ZString name, ZString color, ZString depth, ZString channel, ZString normal, char* out, usz capacity);

<* What a part maker wrote into `buffer`, or TOO_SMALL with nothing usable. *>
fn String? written(usz length, char[] buffer) => length < buffer.len ? (String)buffer[:length] : TOO_SMALL~;

<* The parts, made for the program's own textures into `buffer` (see fluxion_smooth.h). *>
fn String? catmull_rom(ZString name, ZString texture, char[] buffer)
	=> written(fx_smooth_catmull_rom(name, texture, buffer.ptr, buffer.len), buffer);
fn String? upsample(ZString name, ZString low, ZString low_depth, char[] buffer)
	=> written(fx_smooth_upsample(name, low, low_depth, buffer.ptr, buffer.len), buffer);
fn String? resolve(ZString name, ZString current, ZString history, ZString motion, ZString depth, ZString channel, char[] buffer)
	=> written(fx_smooth_resolve(name, current, history, motion, depth, channel, buffer.ptr, buffer.len), buffer);
fn String? upscale(ZString name, ZString current, ZString history, ZString motion, ZString depth, ZString channel, char[] buffer)
	=> written(fx_smooth_upscale(name, current, history, motion, depth, channel, buffer.ptr, buffer.len), buffer);
fn String? gather(ZString name, ZString current, ZString history, ZString motion, char[] buffer)
	=> written(fx_smooth_gather(name, current, history, motion, buffer.ptr, buffer.len), buffer);
fn String? atrous_pass(ZString name, ZString color, ZString depth, ZString channel, ZString normal, char[] buffer)
	=> written(fx_smooth_atrous_pass(name, color, depth, channel, normal, buffer.ptr, buffer.len), buffer);
