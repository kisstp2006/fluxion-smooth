// SPDX-License-Identifier: BSD-2-Clause

//! The CPU side of the smoothing pieces, timed: what a frame asks of them
//! before it draws, and the blue noise maker.
//!
//!   zig build bench                          timings, printed
//!   zig build bench -- --out smooth.json     and written as fluxion-bench-v1
//!   zig build bench -- --only noise          only the cases whose name has "noise"
//!   zig build bench -- --rounds 15           more rounds (default 9, --quick 5)
//!
//! Jittered projections and Halton offsets over many frames, both kinds of
//! noise evaluated over a 64 x 64 tile (as a CPU-side effect or a test
//! does), the history tracker through frames with several views (cameras,
//! shadow cascades, a tool's picture in picture), and the void-and-cluster
//! maker at two sizes. The passes themselves run on the GPU and are not here.

const std = @import("std");
const builtin = @import("builtin");
const smooth = @import("fluxion_smooth");
const math = @import("fluxion_math");

const Allocator = std.mem.Allocator;
const Io = std.Io;

const lib_name = "smooth";

const frame_count = 1024;
const tile = smooth.noise.size;

pub fn main(init: std.process.Init) !void {
    const arena = init.arena.allocator();
    const gpa = init.gpa;
    var bench = try Bench.fromArgs(init, lib_name);

    var prng = std.Random.DefaultPrng.init(0x5eed_5300);
    const random = prng.random();

    const projection = math.perspective(.{ .fov_y = math.radians(60), .aspect = 16.0 / 9.0, .near = 0.1, .far = 500, .clip = math.Clip.vulkan });

    // ------------------------------------------------------------- jitter
    const Jittering = struct { projection: math.Mat4, jitter: smooth.Jitter };
    try bench.run("jitter-apply-x1024-frames", .{ .items = frame_count }, Jittering{ .projection = projection, .jitter = .{} }, struct {
        fn operation(input: Jittering) void {
            for (0..frame_count) |frame| std.mem.doNotOptimizeAway(input.jitter.apply(input.projection, frame, 2560, 1440));
        }
    }.operation);
    try bench.run("jitter-offset-upscaling-2x-x1024-frames", .{ .items = frame_count }, smooth.Jitter.upscaling(2), struct {
        fn operation(jitter: smooth.Jitter) void {
            for (0..frame_count) |frame| std.mem.doNotOptimizeAway(jitter.offset(frame));
        }
    }.operation);
    try bench.run("halton-base2-base3-x4096", .{ .items = 4096 }, @as(u32, 1), struct {
        fn operation(first: u32) void {
            var sum: f32 = 0;
            for (first..first + 4096) |index| sum += smooth.jitter.halton(@intCast(index), 2) + smooth.jitter.halton(@intCast(index), 3);
            std.mem.doNotOptimizeAway(sum);
        }
    }.operation);

    // ------------------------------------------------------------- noise
    try bench.run("noise-ign-tile-64x64", .{ .items = tile * tile }, @as(f32, 7), struct {
        fn operation(frame: f32) void {
            var sum: f32 = 0;
            for (0..tile) |y| for (0..tile) |x| {
                sum += smooth.noise.ign(@floatFromInt(x), @floatFromInt(y), frame);
            };
            std.mem.doNotOptimizeAway(sum);
        }
    }.operation);
    try bench.run("noise-blue-at-tile-64x64", .{ .items = tile * tile }, @as(u64, 7), struct {
        fn operation(frame: u64) void {
            var sum: f32 = 0;
            for (0..tile) |y| for (0..tile) |x| {
                sum += smooth.noise.blueAt(@intCast(x), @intCast(y), frame);
            };
            std.mem.doNotOptimizeAway(sum);
        }
    }.operation);

    // ------------------------------------------------------------- history
    // Eight views a frame - a main camera, four shadow cascades, a reflection
    // probe face, an editor viewport, a minimap - each moving a little, one
    // of them seen twice (a capture after drawing), one cut now and then.
    const view_count = 8;
    const view_projections = try arena.alloc(math.Mat4, frame_count * view_count);
    for (view_projections) |*view_projection| {
        const eye = math.vec3((random.float(f32) - 0.5) * 50, 10 + random.float(f32), (random.float(f32) - 0.5) * 50);
        view_projection.* = projection.mul(math.lookAt(eye, .zero, .unit_y, .right));
    }
    const Tracking = struct { gpa: Allocator, tracker: smooth.Tracker, view_projections: []const math.Mat4 };
    var tracking: Tracking = .{ .gpa = gpa, .tracker = .{}, .view_projections = view_projections };
    defer tracking.tracker.deinit(gpa);
    try bench.run("tracker-8-views-x1024-frames", .{ .items = frame_count * view_count }, &tracking, struct {
        fn operation(state: *Tracking) !void {
            var fresh: usize = 0;
            for (0..frame_count) |frame| {
                state.tracker.beginFrame();
                if (frame % 120 == 0) state.tracker.cut(5);
                for (0..view_count) |view| {
                    const seen = try state.tracker.see(state.gpa, view, state.view_projections[frame * view_count + view], 1920, 1080);
                    fresh += @intFromBool(seen.fresh);
                }
                _ = try state.tracker.see(state.gpa, 0, state.view_projections[frame * view_count], 1920, 1080);
            }
            std.mem.doNotOptimizeAway(fresh);
        }
    }.operation);

    // ------------------------------------------------------------- blue noise maker
    // What `zig build blue-noise` runs, at sizes below the shipped 64 x 64.
    const Making = struct { gpa: Allocator, side: u32 };
    inline for (.{ 16, 32 }) |side| {
        try bench.run(std.fmt.comptimePrint("make-blue-noise-{d}x{d}", .{ side, side }), .{ .items = side * side }, Making{ .gpa = gpa, .side = side }, struct {
            fn operation(input: Making) !void {
                const made = try smooth.noise.makeBlueNoise(input.gpa, input.side, 0x5eed);
                defer input.gpa.free(made);
                std.mem.doNotOptimizeAway(made[0]);
            }
        }.operation);
    }

    try bench.finish();
}

// -------------------------------------------------------------------------
// The timing harness: the same in every Fluxion library's bench.
// -------------------------------------------------------------------------

/// How much one operation does, for the throughput figures.
const Work = struct {
    /// Bytes read or written per operation; gives GB/s when non-zero.
    bytes: u64 = 0,
    /// Things done per operation (keys hashed, vectors transformed); gives
    /// ns per item and items a second when more than one.
    items: u64 = 1,
    /// Further figures of the case's own, written into `extra` as they are.
    extra: []const Extra = &.{},
};

const Extra = struct { key: []const u8, value: f64 };

const Result = struct {
    case: []const u8,
    ns_median: f64,
    ns_p95: f64,
    iters: u64,
    work: Work,
};

const Bench = struct {
    lib: []const u8,
    gpa: Allocator,
    arena: Allocator,
    io: Io,
    rounds: usize,
    only: ?[]const u8,
    out_path: ?[]const u8,
    stdout: Io.File.Writer,
    stdout_buffer: [4096]u8,
    results: std.ArrayList(Result),

    const max_rounds = 64;
    const round_target_ns: u64 = 30 * std.time.ns_per_ms;

    fn fromArgs(init: std.process.Init, lib: []const u8) !*Bench {
        const arena = init.arena.allocator();
        const args = try init.minimal.args.toSlice(arena);
        const bench = try arena.create(Bench);
        bench.* = .{
            .lib = lib,
            .gpa = init.gpa,
            .arena = arena,
            .io = init.io,
            .rounds = 9,
            .only = null,
            .out_path = null,
            .stdout = undefined,
            .stdout_buffer = undefined,
            .results = .empty,
        };
        bench.stdout = .init(.stdout(), init.io, &bench.stdout_buffer);
        var index: usize = 1;
        while (index < args.len) : (index += 1) {
            const argument = args[index];
            const value = if (index + 1 < args.len) args[index + 1] else "";
            if (std.mem.eql(u8, argument, "--out")) {
                bench.out_path = value;
                index += 1;
            } else if (std.mem.eql(u8, argument, "--only")) {
                bench.only = value;
                index += 1;
            } else if (std.mem.eql(u8, argument, "--rounds")) {
                bench.rounds = std.math.clamp(try std.fmt.parseInt(usize, value, 10), 1, max_rounds);
                index += 1;
            } else if (std.mem.eql(u8, argument, "--quick")) {
                bench.rounds = 5;
            } else {
                std.debug.print("unknown argument: {s}\n", .{argument});
                return error.BadArgument;
            }
        }
        try bench.writer().print("{s:<44}{s:>12}{s:>12}{s:>9}{s:>12}\n", .{ "case", "median", "p95", "spread", "throughput" });
        return bench;
    }

    fn writer(bench: *Bench) *Io.Writer {
        return &bench.stdout.interface;
    }

    fn nanosSince(bench: *Bench, start: Io.Timestamp) u64 {
        const elapsed = start.durationTo(Io.Timestamp.now(bench.io, .awake));
        return @intCast(@max(elapsed.nanoseconds, 0));
    }

    /// Times `operation(context)`: each round repeats it until the round
    /// takes at least 30 ms, and the result is the time of one operation.
    fn run(bench: *Bench, name: []const u8, work: Work, context: anytype, comptime operation: anytype) !void {
        if (bench.only) |filter| if (std.mem.indexOf(u8, name, filter) == null) return;

        // Warm up, then double the repetitions until a batch is long enough
        // to time, and scale that up to a round.
        var repetitions: u64 = 1;
        while (true) {
            const start = Io.Timestamp.now(bench.io, .awake);
            for (0..repetitions) |_| try call(operation, context);
            const elapsed = bench.nanosSince(start);
            if (elapsed >= round_target_ns / 16) {
                repetitions = @max(1, (repetitions * round_target_ns + elapsed - 1) / elapsed);
                break;
            }
            repetitions *= 2;
        }

        var samples: [max_rounds]f64 = undefined;
        for (samples[0..bench.rounds]) |*sample| {
            const start = Io.Timestamp.now(bench.io, .awake);
            for (0..repetitions) |_| try call(operation, context);
            sample.* = @as(f64, @floatFromInt(bench.nanosSince(start))) / @as(f64, @floatFromInt(repetitions));
        }
        const sorted = samples[0..bench.rounds];
        std.mem.sort(f64, sorted, {}, std.sort.asc(f64));
        const p95_index = @min(sorted.len - 1, (sorted.len * 95 + 99) / 100 - 1);
        // A floor of a picosecond keeps the rates finite.
        const result: Result = .{
            .case = name,
            .ns_median = @max(sorted[sorted.len / 2], 1e-3),
            .ns_p95 = @max(sorted[p95_index], 1e-3),
            .iters = repetitions * bench.rounds,
            .work = work,
        };
        try bench.results.append(bench.arena, result);
        try bench.print(result);
    }

    /// Adds figures measured after the fact (how fragmented a heap ended up)
    /// to the case just run; nothing when `--only` skipped it.
    fn annotateLast(bench: *Bench, name: []const u8, extra: []const Extra) !void {
        if (bench.results.items.len == 0) return;
        const last = &bench.results.items[bench.results.items.len - 1];
        if (!std.mem.eql(u8, last.case, name)) return;
        const joined = try bench.arena.alloc(Extra, last.work.extra.len + extra.len);
        @memcpy(joined[0..last.work.extra.len], last.work.extra);
        @memcpy(joined[last.work.extra.len..], extra);
        last.work.extra = joined;
        for (extra) |figure| try bench.writer().print("{s:<44}{s} = {d:.4}\n", .{ "", figure.key, figure.value });
        try bench.writer().flush();
    }

    fn call(comptime operation: anytype, context: anytype) !void {
        const ReturnType = @typeInfo(@TypeOf(operation)).@"fn".return_type.?;
        if (@typeInfo(ReturnType) == .error_union) {
            try operation(context);
        } else {
            operation(context);
        }
    }

    fn print(bench: *Bench, result: Result) !void {
        const out = bench.writer();
        try out.print("{s:<44}{d:>9.3} us{d:>9.3} us{d:>8.1}%", .{
            result.case, result.ns_median / 1e3, result.ns_p95 / 1e3, spreadPercent(result),
        });
        if (result.work.bytes > 0) {
            try out.print("{d:>8.2} GB/s", .{gigabytesPerSecond(result)});
        } else if (result.work.items > 1) {
            try out.print("{d:>8.2} ns/item", .{result.ns_median / @as(f64, @floatFromInt(result.work.items))});
        } else {
            try out.print("{d:>8.2} Mop/s", .{1e3 / result.ns_median});
        }
        try out.writeAll("\n");
        try out.flush();
    }

    fn spreadPercent(result: Result) f64 {
        return if (result.ns_median > 0) 100 * (result.ns_p95 - result.ns_median) / result.ns_median else 0;
    }

    fn gigabytesPerSecond(result: Result) f64 {
        return @as(f64, @floatFromInt(result.work.bytes)) / result.ns_median;
    }

    fn finish(bench: *Bench) !void {
        defer bench.writer().flush() catch {};
        const path = bench.out_path orelse return;
        var json: Io.Writer.Allocating = .init(bench.gpa);
        defer json.deinit();
        const w = &json.writer;
        try w.print("{{\"schema\": \"fluxion-bench-v1\", \"lib\": \"{s}\", \"machine\": {{\"cpu\": \"{s}\", \"arch\": \"{s}\", \"os\": \"{s}\"}}, \"optimize\": \"{s}\", \"rounds\": {d},\n \"results\": [\n", .{
            bench.lib, builtin.cpu.model.name, @tagName(builtin.cpu.arch), @tagName(builtin.os.tag), @tagName(builtin.mode), bench.rounds,
        });
        for (bench.results.items, 0..) |result, index| {
            const items: f64 = @floatFromInt(result.work.items);
            try w.print("  {{\"lib\": \"{s}\", \"case\": \"{s}\", \"better\": \"lower\", \"ns_median\": {d}, \"ns_p95\": {d}, \"bytes\": {d}, \"iters\": {d}, \"extra\": {{\"spread_pct\": {d:.2}, \"ns_per_op\": {d:.3}, \"ops_per_s\": {d:.1}", .{
                bench.lib,                                         result.case,
                @as(u64, @intFromFloat(@round(result.ns_median))), @as(u64, @intFromFloat(@round(result.ns_p95))),
                result.work.bytes,                                 result.iters,
                spreadPercent(result),                             result.ns_median,
                1e9 / result.ns_median,
            });
            if (result.work.bytes > 0) try w.print(", \"gb_per_s\": {d:.3}", .{gigabytesPerSecond(result)});
            if (result.work.items > 1) try w.print(", \"items\": {d}, \"ns_per_item\": {d:.3}, \"items_per_s\": {d:.1}", .{
                result.work.items, result.ns_median / items, 1e9 * items / result.ns_median,
            });
            for (result.work.extra) |extra| try w.print(", \"{s}\": {d:.4}", .{ extra.key, extra.value });
            try w.print("}}}}{s}\n", .{if (index + 1 < bench.results.items.len) "," else ""});
        }
        try w.writeAll(" ]}\n");
        try Io.Dir.cwd().writeFile(bench.io, .{ .sub_path = path, .data = json.written() });
        try bench.writer().print("wrote {s}\n", .{path});
    }
};
