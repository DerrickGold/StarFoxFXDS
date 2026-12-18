# StarFoxDS

An unofficial, experimental port of Star Fox US revision 2 to the original 4 MiB Nintendo DS.
The build translates the game's 65C816 and Super FX programs to C. The ARM9
runs both processors' generated code and presents their output through the DS
tile and sprite engines. The ARM7 runs audio. No Super FX BIOS is required.

**Current scope** includes the opening, title and a reproducible route
into early Corneria. The port is still below original speed. The
[flight check](tools/host/CORNERIA.md) flags a video memory mismatch
on the default schedule. The [clocked experiment](tools/cadence/README.md#clocked-replay)
matches the 901 aligned Corneria video-memory samples on the host.
The [timed 4 MiB results](docs/CARTRIDGE.md#cost-of-cpu-checkpoints-and-super-fx-execution)
measure the opening and the first 225 scored flight updates separately.
In the recorded benchmark, the [clocked build with fast boot](docs/CARTRIDGE.md#integrated-fast-boot)
reaches 70.06% of original speed in the opening and 52.30% in flight.
Flight excludes startup and audio loading. The intro
still misses some update intervals. Later gameplay, audio quality
and real DS timing are unverified.

For the exact benchmark flags, saved controls and next experiments, see the
[optimization handover](docs/OPTIMIZATION_HANDOVER.md).

## Local build

Clone with `--recurse-submodules` or run the following from the project
root after cloning or pulling changes.

```sh
git submodule update --init --recursive
```

This checks out the pinned [compiler and runtime](snesrecomp-go) and
[DS platform layer](snesrecomp-nds). Run Make from the same directory.
Install Go (see the two modules' `go.mod` files), Make and BlocksDS with
the Wonderful ARM toolchain. The default toolchain path is `/opt/wonderful`.

Supply your own headerless Star Fox US revision 2 dump as `sf.sfc` in the
project root. Both build targets verify the [cartridge fingerprint](docs/CARTRIDGE.md#identify-the-input).
The repository excludes the ROM, generated game code and build outputs.

```sh
make debug
make run
```

`make debug` writes **build/debug/StarFoxDS.nds** with an embedded copy of
your game for private tests. `make run` builds it and launches the optional
instrumented melonDS interpreter with stock memory. Set
`MELONDS=/path/to/melonds-stock` to select that runner. A standard
melonDS installation can open the debug file directly.
The first upload can keep the top screen black for several seconds.
[Fast boot](docs/CARTRIDGE.md#integrated-fast-boot) is enabled by default.
It computes verified boot ROM handshakes and reserves 8 KiB of ARM7
sample space for upload code. Use `FAST_BOOT=0` to restore the previous
single-byte handshake and decoded sample capacity.
The lower panel reports guest video ticks. A complete 3D picture takes
several ticks. Use Start during the opening to request the shorter route
to the title. In the local interactive runner Start is Enter.

```sh
make release
```

This packages **build/release/StarFoxDS.nds** without the ROM image. Put
the matching `sf.sfc` next to the NDS file on a DLDI volume. If the
launcher provides no usable path, place it at `fat:/sf.sfc`. The loader
checks the image hash. This target is experimental too.

Use `ROM=/path/to/dump.sfc` to select an input when building. The defaults
are compact `-O1`, packed 65C816 runs with `-fnative-relocated-loops`,
native Super FX blocks, the shared `fit` pass and an 8 KiB ROM pager. The shared GSU compiler [links native instruction blocks](docs/CARTRIDGE.md#super-fx-instruction-and-dispatch-results)
and batches horizontal pixel loops, word fills and restoring division. This port
also enables a guarded ARM9 replacement for the flat polygon routine.
Use `make debug POLYGONS=0` to keep the compiler optimizations alone.
The ARM7 uses [upload-only packet polling](docs/CARTRIDGE.md#audio-transfer-measurements)
with separate paths for the boot ROM and sound RAM. Ordinary playback
keeps individual port accesses.
Use `make debug CLOCKS=1 CLIP_HEIGHT=1` for the separate timing trial.
The optional `GSU_CLUSTERS=1` flag lets connected Super FX code share a
dispatch function. `GSU_EDGE_LOCALS=1` passes register values directly
between eligible regions. `GSU_CYCLES=1` moves closed loop groups
into separate functions. `GSU_BRANCHES=1` shares credit tests between
conditional successors. `GSU_MASKS=1` batches proven mask drawing loops.
`GSU_LAYOUT=1` enables finer placement and guarded returns.
`GSU_MATH=1` enables [fixed-point math recognition and fusion](docs/CARTRIDGE.md#composable-math-trial),
including [signed byte reductions](docs/CARTRIDGE.md#signed-byte-reductions).
`GSU_GUARDED=1` tries [memory loops with conditional exits](docs/CARTRIDGE.md#guarded-memory-loops).
It remains off by default after a slower timed flight.
`HDMA_STABLE=1` reuses stable scanline spans.
`PRESENT=1` skips publishing unchanged pictures on DS.
`DISCOVERY=1` enables [command and callback discovery](docs/CARTRIDGE.md#experimental-command-and-callback-discovery)
and checks the generated dispatch table against the known entry points.
The default uses the checked-in entry lists. With `CLOCKS=1`, `CLOCK_LOOPS=1`
also permits bounded CPU loops before a scheduling deadline.
Add `CLOCK_WINDOWS=1` for [branching WRAM loops](tools/cadence/README.md#resumable-cpu-loops).
With `CLOCKS=1`, `UPLOAD=1` copies the sound banks of the loading
screens ($03:B109) straight into ARAM instead of one byte per
handshake. See [port/upload.h](port/upload.h) and the
[loading profile](tools/loading/profile.sh).

`COARSE=1` (with `CLOCKS=1`, not `CLOCK_WINDOWS=1`) generates with
`--clock-coarse`: each block charges a constant against the time left
before the next scheduling event, and the clock is settled before a
block that may touch a device, an interrupt, a poll yield or any other
reader ([port/schedule.h](port/schedule.h)). Updates can move by a tick
now and then; the host Corneria window keeps its 225 updates.

Use `CAMERA_PROBE=1` only with `make debug` and `POLYGONS=1` to
[submit unprojected vertices](tools/gpu/README.md#live-camera-space-submission)
to an invisible DS geometry list. The probe adds measurement overhead.
The camera probe defaults to off.
`CLOCKS` uses the compiler’s `--clock-header` and `--clock-hints` for
CPU time. The clocked build also enables `-fcomposed-ir`. Both builds let
`fit` choose a packed handler count from the compiler report and check
the actual instruction TCM usage before accepting a split. See
`build/game/fit.json` for the decision and `build/game/fit-final.json`
for final link measurements. `make regen` alone emits the first pass
because placement needs an ARM link. Use the generated set from
`make debug` for a host comparison with the cartridge.
A guarded callback charges ordinary blocks directly when
no observer or scheduler event needs service. The option also enables
DMA and Super FX line accounting and
168 KiB of read cache in 4 KiB pages. `CLIP_HEIGHT` clips background pixel
writes to the configured screen height for comparison with Snes9x. Both default to
zero and can be tested separately. Repeat the options with `make run`
or it will rebuild the ordinary configuration.
Execution checkpoints drive cooperative scheduling. Keep full
block callbacks enabled when changing the code generation settings.
The port omits auxiliary history writes but retains the PC ring and
live events.
`make clean` removes the local Make and host probe outputs and retains
independent reference captures.

## Verification

For a quick check on a desktop with a C11/C++20 toolchain, zlib and ucontext,
run the following from this directory.

```sh
make regen
sh tools/host/check.sh
```

This uses the same generated CPU and GSU and game callbacks, with resident
ROM, a local SPC and software PPU. It checks six ordered, visible VRAM and
palette checkpoints against [independent Snes9x captures](tools/cadence/README.md)
and exercises Start separately. The logs and PPM images are in `build/host`.
These tests do not measure DS speed or compare every pixel. For a different
window, use e.g. `SF_INTERVAL=1 SF_CAPTURE=1 sh tools/host/run.sh 226`.

After `make debug`, run `sh tools/cadence/boot.sh` for a short timed
4 MiB interpreter check. It requires the runtime to initialize, complete
a guest tick and report no fault. A successful link can still leave
insufficient heap for startup.

After the checks, run `sh tools/host/work.sh` to rank Super FX work by
launch entry, guest PC and execution path. The optional arguments are the
exclusive starting tick and inclusive ending tick, defaulting to 48 and
1,276 on the ordinary schedule. With `CLOCKS=1` the host route and
capture determine the window. The script checks the instruction total on each measured tick and
compares the entire intro with the regular host trace before writing
`build/host/work.csv`. The separate `build/host/intro-blocks.csv` records
CPU checkpoint counts by address, including visits with GO set and
consecutive visits. The [flight run](tools/host/CORNERIA.md) writes
`build/host/flight-blocks.csv`. These are guest work counts. Use the
interpreter to measure elapsed DS time. Profiling stays out of both
cartridge builds.

The [cartridge notes](docs/CARTRIDGE.md#implementation-status) describe the
CPU handoff, observed differences and limits. The [isolated GSU checks](tools/reference/)
exercise the generated program with known inputs on both host and ARM9.
Unexpected dispatches stop with the source, target and register widths.
Do not use the number of elapsed DS display frames as the guest's frame index.

## Drawing and DS 3D experiments

After `make debug` or `make regen`, run `sh tools/host/spans.sh` to compare
scalar pixels, compiled spans and the polygon replacement. It replays the
intro and checks each accepted polygon against the generated code at the
same instruction boundary. See the [latest 4 MiB measurements](docs/CARTRIDGE.md#super-fx-memory-and-dispatch)
and the [timed interpreter command](tools/cadence/README.md#clocked-replay)
for the guest tick windows.

Run `sh tools/gpu/flight.sh` after the clocked host flight check for a
[per-picture geometry estimate](tools/gpu/README.md#checking-the-command-count-during-gameplay).
Run `sh tools/gpu/fans.sh` to compare six
[polygon rendering choices](tools/gpu/README.md#corneria-quality-and-speed-tradeoffs)
across all 225 flight pictures. `sh tools/gpu/dependencies.sh` checks
which guest reads change if the CPU omits those pixels.

The [flight cost breakdown](tools/gpu/README.md#flight-budget) puts
the named drawing functions at about 15% of the remaining time gap
even if they could run for free. The [GPU probe](tools/gpu/) extracts the original projected vertices before
the Super FX rasterizer. Run `sh tools/gpu/run.sh 254` or
`sh tools/gpu/run.sh 986` for an isolated stock DS rendering test. Its
temporary cartridge and captured data stay in `build/gpu`. The game uses
the CPU path because guest pixel reads and DMA still need the exact
framebuffer. See [graphics interception](docs/CARTRIDGE.md#graphics-interception).
