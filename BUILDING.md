# Build and test StarFoxDS

See the [player guide](README.md) for installation, screenshots and ROM identity.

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
The top screen stays black for a few seconds at power-on.
[Native uploads](docs/CARTRIDGE.md#planet-zoom-loading-and-the-checkpoint)
(`UPLOAD=1`, the default) send the sound driver straight into sound memory.
With `UPLOAD=0`, [fast boot](docs/CARTRIDGE.md#integrated-fast-boot)
computes verified boot ROM handshakes instead and reserves 8 KiB of ARM7
sample space for upload code. `FAST_BOOT=0` restores the previous
single-byte handshake and decoded sample capacity.
Tap **DEBUG** on the lower screen to see guest video ticks. A 3D picture takes
several ticks. Use Start during the opening to request the shorter route
to the title. In the local interactive runner Start is Enter.

```sh
make release
```

Plain `make` and `make release` run the Go packaging tests, build the
external-ROM cartridge and verify its memory layout, ROM fingerprint and
NitroFS file table. The only NitroFS entry is `port.txt`. The packager
reads a fixed list of files and produces these outputs.

| Output under `build/release/` | Purpose |
| --- | --- |
| `StarFoxDS.nds` | Original DS cartridge, external ROM required |
| `StarFoxDS-v0.4.1.zip` | Cartridge, player guide, release notes, screenshots and license notices |
| `StarFoxDS.nds.sha256` | Digests of the cartridge and ZIP |

Keep the ZIP and checksum file as release assets outside Git. Use
`go test ./tools/release` to check the packager without a ROM or SDK.

The cartridge contains compiled game logic and omits the original ROM image. Put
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
| Rendering | `GPU3D=1`, `GPU3D_TEXTURES=1`, `GPU3D_PACE=model`, `PRESENT=1`, `TILT=1`, `CLIP_HEIGHT=1` and `HDMA_STABLE=1`. `POLYGONS=1` counts with `GPU3D=0` only |
| Touch menu | `MENU=1`, flight picture limit `LIMIT=15`, Smooth Motion available and initially off (`GLIDE=2`) |
| Game hooks | Guarded object contact checks (`CONTACT=1`), passes over the live objects (`OBJECTS=1`) and native sound bank transfers (`UPLOAD=1`) |
| Memory and boot | `FIT=1`, paged ROM and ARM7 audio. `FAST_BOOT=1` with `UPLOAD=0` only |

The [touch menu](port/menu.h) adjusts volume and flight speed. The game
moves once per Super FX picture. `LIMIT=10` through `LIMIT=20` set the
initial maximum pictures per second during flight. `make debug MENU=0`
restores the status panel and defaults to uncapped flight. Timing replays
with `GPU3D_PACE=oracle` require `MENU=0 LIMIT=0` and select both automatically.

### Smooth Motion

Both `make release` and `make debug` include the [interpolation switch](docs/CARTRIDGE.md#in-between-pictures). The DS draws intermediate pictures without advancing the game. The flight limit defaults to 15 with either switch setting.

| Build setting | Player experience |
| --- | --- |
| `GLIDE=2` (default) | Smooth Motion starts off. Tap the switch to enable it. |
| `GLIDE=1` | Smooth Motion starts on. Tap the switch to disable it. |
| `GLIDE=0` | Omit interpolation and its switch to save memory and reduce display latency. |

Including interpolation uses about 49 KB of extra heap and adds one refresh of display latency even with the switch off. The default falls back to `GLIDE=0` for builds without the menu or any required feature (`GPU3D=1 TILT=1 OBJECTS=1 PRESENT=1`). Explicit overrides still apply.

### Rendering and audio

The [3D renderer](tools/gpu3d/README.md) draws supported shapes using the
DS geometry engine. Textures use VRAM bank D, leaving bank C for the ARM7
sample cache. `GPU3D_TEXTURES=0` preserves the larger cache but omits billboards,
in-scene text and textured faces. `GPU3D=0` uses the software
renderer throughout. With the other defaults it works in the desktop checks only
(`make regen`): the cartridge no longer fits in 4 MiB (12-19).
[Native uploads](port/upload.h) accelerate loading
screens. Ordinary playback keeps individual audio port accesses.

Most of the game is stored as packed records that an interpreter runs, which
saves memory. The blocks in [compact-hot-pcs.txt](recomp/compact-hot-pcs.txt)
run every frame somewhere in the campaign and stay ordinary C, several times
faster. After a change to the game configuration, count them again with
`sh tools/host/hot.sh` and rebuild. `sh tools/host/hot.sh 0.5` keeps more
blocks, for more memory.

The clocked scheduler uses [constant CPU block costs](port/schedule.h)
and settles the clock before observable events. `CLOCKS=0` also turns
off the dependent loop, contact, object, upload and coarse timing defaults.
`CLOCK_WINDOWS=1` selects [resumable loops](tools/cadence/README.md#resumable-cpu-loops)
and disables coarse timing unless explicitly overridden.

With `COARSE=1`, the normal game adapter owns its clock budget and settles
it at interrupts, DMA and handoffs to the host. The contact probe retains
the runtime's callback checks. With `GPU3D=1` and `CLOCKS=1`, native
drawings can wait until their expected completion line for the next grant.
Before a poll, rate change or frame boundary, the scheduler credits the
lines already earned. `sh tools/host/check.sh` tests both Super FX rates
and verifies that an early poll cannot lose work or complete a job twice.

`HDMA_STABLE=1` samples the HDMA timing estimate every eighth display
frame. A change of raster origin also rebuilds the line calendar. Transfers
still run on every scheduled line. Use `HDMA_STABLE=0` to recalculate the
estimate every frame.

For a controlled comparison, use `make clean && make debug PERFORMANCE=0`
to restore the previous defaults. That schedule has a known Corneria video
memory mismatch. Individual overrides still work, for example
`make debug COARSE=0`. Repeat any overrides with `make run` because it
rebuilds the debug image. Use `make clean` when changing revisions.

`DISCOVERY=1`, the default, enables [command and callback discovery](docs/CARTRIDGE.md#experimental-command-and-callback-discovery)
and checks generated dispatch entries against the known inventory.
`GSU_CYCLES`, `GSU_GUARDED` and the [camera probe](tools/gpu/README.md#live-camera-space-submission)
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
sh tools/gpu3d/glide.sh    # synthetic movement and scene capacity, no ROM required
```

This uses the same generated CPU and GSU and game callbacks, with resident
ROM, a local SPC and software PPU. It checks six ordered mode, frame and
palette checkpoints against [independent Snes9x captures](tools/cadence/README.md)
and exercises Start separately. With GPU3D, the final picture lives outside
guest VRAM. Use the [software replay](tools/cadence/README.md#clocked-replay)
for VRAM comparisons. The logs and PPM images are in `build/host`.

Three more checks cover the whole campaign. Each needs a `make debug` or
`make regen` first.

```sh
sh tools/host/tour.sh       # flies all 19 stages and stops at missing code
sh tools/objects/check.sh   # the same flights, native passes against translated ones
sh tools/warp.sh 2 - shield build/debug/StarFoxDS.nds build/debug/stage2.nds
```

The last one copies a debug cartridge that starts the campaign at stage 2 with
a full shield. `continue` in place of the number opens the Continue screen.
The copy contains your ROM, as every debug cartridge does.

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
