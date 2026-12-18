# StarFoxDS

An unofficial, experimental port of Star Fox US revision 2 to the original 4 MiB Nintendo DS.
The build translates the game's 65C816 and Super FX programs to C. The ARM9
runs the generated code and uses the DS tile, sprite and 3D engines.
The ARM7 handles audio. No Super FX BIOS is required.

**Current scope** includes the opening, title and a reproducible route
into early Corneria. The [3D renderer](tools/gpu3d/README.md) trades some
pixel accuracy for speed. Flight timing is measured over 225 game updates,
separately from startup and sound loading. The original takes several video
ticks per new picture. Full-game timing and audio quality on hardware remain
unverified. The [timed gameplay build](tools/gpu3d/README.md#gameplay-timing)
completed 225 Corneria updates in 15.823 seconds on the stock 4 MiB
interpreter, compared with 14.975 seconds in the original.

For earlier software benchmarks, saved controls and experiments, see the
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

Use `ROM=/path/to/dump.sfc` to select an input when building.

## Gameplay defaults

`make release`, `make debug`, `make run` and `make regen` use the same
`PERFORMANCE=1` settings. Run `make help` to see the selected options.
The build prints the timing, renderer and upload switches before translation.

| Area | Enabled by default |
| --- | --- |
| CPU | Compact `-O1`, packed runs, relocated loops, `CLOCKS=1`, `CLOCK_LOOPS=1` and `COARSE=1` |
| Super FX | `GSU_CLUSTERS`, `GSU_EDGE_LOCALS`, `GSU_BRANCHES`, `GSU_MASKS`, `GSU_LAYOUT` and `GSU_MATH` |
| Rendering | `GPU3D=1`, `GPU3D_TEXTURES=1`, `GPU3D_PACE=model`, `PRESENT=1`, `CLIP_HEIGHT=1`, `HDMA_STABLE=1` and `POLYGONS=1` |
| Game hooks | Guarded object contact checks (`CONTACT=1`) and native sound bank transfers (`UPLOAD=1`) |
| Memory and boot | `FIT=1`, paged ROM, ARM7 audio and `FAST_BOOT=1` |

The [3D renderer](tools/gpu3d/README.md) draws supported shapes using the
DS geometry engine. Textures use VRAM bank D, leaving bank C for the ARM7
sample cache. `GPU3D_TEXTURES=0` preserves the larger cache and sends
textured launches back to the Super FX. `GPU3D=0` uses the software
renderer throughout. [Native uploads](port/upload.h) accelerate loading
screens. Ordinary playback keeps individual audio port accesses.

The clocked scheduler uses [constant CPU block costs](port/schedule.h)
and settles the clock before observable events. `CLOCKS=0` also turns
off the dependent loop, contact, upload and coarse timing defaults.
`CLOCK_WINDOWS=1` selects [resumable loops](tools/cadence/README.md#resumable-cpu-loops)
and disables coarse timing unless explicitly overridden.

For a controlled comparison, use `make clean && make debug PERFORMANCE=0`
to restore the previous defaults. That schedule has a known Corneria video
memory mismatch. Individual overrides still work, for example
`make debug COARSE=0`. Repeat any overrides with `make run` because it
rebuilds the debug image. Use `make clean` when changing revisions.

`DISCOVERY=1` enables [command and callback discovery](docs/CARTRIDGE.md#experimental-command-and-callback-discovery)
and checks generated dispatch entries against the known inventory.
Discovery, `GSU_CYCLES`, `GSU_GUARDED` and the [camera probe](tools/gpu/README.md#live-camera-space-submission)
remain opt-in. The camera and drawing-cost probes default to the software renderer.

The shared `fit` pass checks the linked ARM9 image against 4 MiB.
See `build/game/fit.json` and `build/game/fit-final.json`. Use the
generated set from `make debug` for host comparisons. `make regen`
only emits the first pass because final placement requires an ARM link.

## Verification

For a quick check on a desktop with a C11/C++20 toolchain, zlib and ucontext,
run the following from this directory.

```sh
make regen
sh tools/host/check.sh
```

This uses the same generated CPU and GSU and game callbacks, with resident
ROM, a local SPC and software PPU. It checks six ordered mode, frame and
palette checkpoints against [independent Snes9x captures](tools/cadence/README.md)
and exercises Start separately. With GPU3D, the final picture lives outside
guest VRAM. Use the [software replay](tools/cadence/README.md#clocked-replay)
for VRAM comparisons. The logs and PPM images are in `build/host`.
These tests do not measure DS speed or compare every pixel. For a different
window, use e.g. `SF_INTERVAL=1 SF_CAPTURE=1 sh tools/host/run.sh 226`.

After `make debug`, run `sh tools/cadence/boot.sh` for a short timed
4 MiB interpreter check. It requires the runtime to initialize, complete
a guest tick and report no fault. A successful link can still leave
insufficient heap for startup.

For a [timed flight](tools/host/CORNERIA.md#timed-4-mib-comparison), run the host intro
and Corneria checks on the same debug build. The full VRAM comparison
reports a mismatch with GPU3D.

After the software replay, run `sh tools/host/work.sh` to rank Super FX work by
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

After `make debug PERFORMANCE=0`, run `sh tools/host/spans.sh` to compare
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
temporary cartridge and captured data stay in `build/gpu`. This older probe
measures the software path. The default renderer
is described in the [3D notes](tools/gpu3d/README.md).
See [graphics interception](docs/CARTRIDGE.md#graphics-interception).
