// SPDX-License-Identifier: MIT OR Apache-2.0
// The C3 module against the C core: jitter, noise, the tracker, the
// histories with textures of the test's own, and the shader parts. Run with
// `zig build test-c3 -Dc3c=<path to c3c>`.
module fluxion::smooth::tests;
import fluxion::smooth;
import std::math;

fn void jitter() @test
{
	assert(smooth::abi_version() == smooth::ABI_VERSION);
	assert(smooth::halton(1, 2) == 0.5f && smooth::halton(3, 2) == 0.75f && smooth::halton(5, 0) == 0);
	assert(math::abs(smooth::halton(1, 3) - 1.0f / 3) < 1e-6f);
	smooth::Jitter sixteen = { 16 };
	assert(sixteen.offset(3).x == sixteen.offset(19).x);
	assert(smooth::upscaling(2).length == 32 && smooth::upscaling(4).length == 64);

	// The moved projection differs from the plain one only in the clip
	// offset, by twice the offset over the size.
	smooth::Mat4 identity = { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } } };
	smooth::Mat4 moved = smooth::DEFAULT_JITTER.apply(identity, 2, 1280, 720);
	smooth::Vec2 o = smooth::DEFAULT_JITTER.offset(2);
	assert(moved.cols[3][0] == 2 * o.x / 1280 && moved.cols[3][1] == 2 * o.y / 720 && moved.cols[0][0] == 1);
}

fn void noise() @test
{
	char[64 * 64] made;
	smooth::make_blue_noise(64, 1, &made)!!;
	assert(made == smooth::blue_noise);
	assert(@catch(smooth::make_blue_noise(0, 1, &made)) == smooth::INVALID_ARGUMENT);
	assert(@catch(smooth::make_blue_noise(65, 1, &made)) == smooth::TOO_SMALL);
	float v = smooth::blue_at(3, 70, 5);
	assert(v >= 0 && v < 1 && smooth::blue_at(3, 6, 5) == v);
	float n = smooth::ign(4, 9, 2);
	assert(n >= 0 && n < 1 && n != smooth::ign(4, 9, 3));
}

fn void tracker() @test
{
	smooth::Tracker views = smooth::create_tracker()!!;
	defer views.destroy();
	smooth::Mat4 a = { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } } };
	smooth::Mat4 b = a;
	b.cols[3][0] = 2;

	views.begin_frame();
	smooth::Seen seen = views.see(7, &a, 640, 480)!!;
	assert(seen.fresh && seen.frames == 1 && seen.previous.cols == a.cols && views.frame() == 1);
	views.begin_frame();
	seen = views.see(7, &b, 640, 480)!!;
	assert(!seen.fresh && seen.frames == 2 && seen.previous.cols == a.cols);
	views.cut(7);
	views.begin_frame();
	assert(views.see(7, &b, 640, 480)!!.fresh);
	for (uint i = 0; i < smooth::FORGET_AFTER + 1; i++) views.begin_frame();
	assert(!views.knows(7));

	assert(smooth::blend(0.1f, 1) == 1 && smooth::blend(0.1f, 4) == 0.25f && smooth::blend(0.1f, 40) == 0.1f);
}

// Textures of the test's own: numbered, and counted while alive.
struct Made { ulong next; int alive; }

fn bool make(void* user, smooth::TextureDesc* desc, ulong* out)
{
	Made* m = user;
	*out = ++m.next;
	m.alive++;
	return true;
}

fn void unmake(void* user, ulong texture) => ((Made*)user).alive--;

fn void histories() @test
{
	Made made;
	smooth::Histories pictures = smooth::create_histories({ &made, &make, &unmake })!!;
	smooth::Key key = { 3, 0 };
	smooth::Pair first = pictures.pair(key, 64, 32, 0, 9)!!;
	assert(first.fresh && first.previous != first.next && made.alive == 2);
	smooth::Pair again = pictures.pair(key, 64, 32, 0, 9)!!;
	assert(again.previous == first.previous && again.next == first.next && !again.fresh);
	pictures.end_frame();
	smooth::Pair second = pictures.pair(key, 64, 32, 0, 9)!!;
	assert(!second.fresh && second.previous == first.next && second.next == first.previous);
	pictures.end_frame();
	assert(pictures.pair(key, 128, 32, 0, 9)!!.fresh && made.alive == 2 && pictures.count() == 1);
	for (uint i = 0; i < smooth::KEEP_FOR + 1; i++) pictures.end_frame();
	assert(pictures.count() == 0 && made.alive == 0);
	pictures.destroy();
}

fn void parts() @test
{
	assert(smooth::part_source(smooth::PART_ALL).str_view().contains("smoothClipBox"));
	assert(smooth::part_source(99) == null);
	char[16384] buffer;
	String made = smooth::atrous_pass("blur", "color", "depth", "r", "normals", &buffer)!!;
	assert(made.contains("vec4 blur(") && made.contains("spacing"));
	assert(smooth::resolve("taa", "current", "history", "motion", "depth", "z", &buffer)!!.contains("smoothClipBox"));
	char[8] small;
	assert(@catch(smooth::catmull_rom("history", "texture", &small)) == smooth::TOO_SMALL);
}
