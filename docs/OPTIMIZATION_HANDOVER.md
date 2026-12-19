# Star Fox DS optimization handover

Updated 2026-12-17. The optimization goal is paused. No job needs to be
kept alive. Resume only when asked. Corneria still needs to drop from **31.81 to 16.64 ms per
guest tick** in the timed emulator.

## What success means

Match the original game's pace in each scene on an **original DS with
4 MiB**. A SNES video tick, a DS refresh and a new game picture are
different events. Corneria produces 225 picture changes in 900 guest
ticks, about 15.03 changes per second. A 60-picture target would change
the game. Preserve progression, scheduling, audio and guest-visible
memory. Minor differences in polygon edge coverage on the DS display
are acceptable if measured and disclosed. Preserve what the CPU, Super FX
and DMA read, even when the display uses an approximation.

Keep optimizations reusable. Discover operations from IR and guard
assumptions about memory, widths and deadlines. Use replay profiles to
test a hypothesis. Never select code from a replay, bake a game PC into a
shared optimization or add a game-specific replacement. Existing port
hooks and instrumented observation points can serve as controls.
Have the compiler report useful facts and let `snesds fit` decide DS
placement. Keep the GSU compiler independent of DS hardware.

## Local checkpoint

The table records historical local revisions from before the port's
history was consolidated. Some identifiers may only exist locally.
For current builds run `git submodule update --init --recursive` from
the project root. Record `git rev-parse HEAD` and `git submodule status`
with each new measurement. Set `MELONDS` to the optional runner's path.

| Repository | Branch and tested revision | Where to start |
| --- | --- | --- |
| StarFoxDS | `main` · `01468a13b7a71877140f0436789b732988824f80` | [Build](../Makefile), [adapter](../port/game.c), [scheduler](../port/schedule.h), [polygon hook](../port/polygon.h) |
| snesrecomp-go | `main` · `d27926f65975087f121337d9ea94ca3ae449ce28` | `internal/gsu/`, `internal/mathir/`, `internal/ir/clock_region.go`, `runtime/src/snes/gsu.c` |
| snesrecomp-nds | `main` · `6e4d4010b2a86a3f311b181a40991fa5a0270096` | `arm9/gsu_adapter.h`, `cmd/snesds/fit*.go`, `arm7/spc7.c`, `PORTING.md` |
| melonDS-bigram | `bigram-32mb` · `810dfac343c1a031e816e1fc1546a09d1c232ccc` | `tools/bigram_runner/CACHE_TIMING.md` and `build-core/melonds-stock` |

The runner branch contains two executables. Use **melonds-stock** with
`--ram 0 --no-jit --arm9-cache timed`. The scripts below already pass
these options. The private runner adds guest keys, top-screen hashes,
ARM7 sampling and nested ARM9 spans. An ordinary melonDS GUI build lacks
these measurements. The measured runner SHA-256 was
`4c878177689b9dd0dba5a4d426e19498cb9c3fe8d8c4813d9167fa4d935a6286`.

Use a local headerless US Rev 2 `sf.sfc`, 1 MiB, CRC32 `8FC4E6D0`.
[Check the dump](CARTRIDGE.md#identify-the-input) before investigating
a mismatch. The pinned submodules provide the compiler and the DS runtime.
No Super FX BIOS is needed. See [prerequisites](../BUILDING.md#local-build).
Keep the ROM, generated code, debug cartridge and captures out of Git.
Use each project's own build directory. Keep one current game image
and save logs, reports and hashes before changing flags.

## Reproduce the measured build

First inspect `build/measure/fastmain*` if available. The local saved
control already covers the checks below. Its debug cartridge SHA-256 is
`b75b6367fa884ca4857f641a7198e8825b8d559f2aea2032a515bbeb2e73c28e`.
If the image, ELF and runner are still present, verify them from the game
root with `shasum -a 256 -c build/measure/fastmain.sha256`.

When a new measurement is needed, start in StarFoxDS. If either
`build/reference-video/boot.csv` or `build/reference-video/corneria.csv`
is absent, follow [the reference procedure](../tools/cadence/README.md#boot-and-rendering-checkpoints)
first. Use the same Snes9x libretro core at 100% Super FX frequency,
no CPU overclock. Reference files are independent of the generated game.

~~~sh
mkdir -p build/measure
SF_CLOCK_REPORT=build/measure/clocks.json make debug PERFORMANCE=0 \
  GUEST_OPT=O1 FIT=1 POLYGONS=1 FAST_BOOT=1 \
  CLOCKS=1 CLOCK_LOOPS=1 CLIP_HEIGHT=1 HDMA_STABLE=1 \
  GSU_CLUSTERS=1 GSU_EDGE_LOCALS=1 GSU_BRANCHES=1 GSU_MASKS=1 \
  GSU_LAYOUT=1 GSU_MATH=1
sh tools/cadence/boot.sh
sh tools/host/check.sh
sh tools/host/corneria.sh
~~~

Plain `make debug` now uses the [gameplay defaults](../BUILDING.md#gameplay-defaults).
`PERFORMANCE=0` preserves the historical starting point for this comparison.
The command above uses compact O1, a 42 × 4 KiB ROM cache and actual
link-driven placement. Leave `CLOCK_WINDOWS`, `GSU_GUARDED`,
`GSU_CYCLES` and `CAMERA_PROBE` off for the control. Keep full block
callbacks. The scheduler relies on them. Repeating `make run` without
the same flags rebuilds the default. `make release` loads an external ROM.
Do not run `make regen` between the final link and host checks, because
it only emits the first generation before fit.

Run these separately, keeping the exit status and log of each.

~~~sh
INTRO_HOST=build/host/intro.log FRAMES=6700 sh tools/cadence/intro.sh
~~~

The intro deliberately fails its strict reference gate today. Expect
409/409 ordered opening GAMEFRAME samples but only 359/408 matching
intervals. Inspect any other failure. Do not suppress errors globally or
treat the reported time as a pass. The independent flight check is usable.

~~~sh
FRAMES=17000 sh tools/cadence/flight.sh
~~~

The host drives eight Start presses at guest boundaries. The flight script
derives the same input schedule for the DS. Compare the game counter from
402 to 627, phase 06, Mode 2, host ticks 4951–5851 against original
6000–6900. Never optimize for a fixed DS refresh number. For changes
touching timing, control flow or bus ownership also run [the extended
25,200-scan check](../tools/cadence/README.md#clocked-replay) with the
10,800-tick host trace. The merged fast-boot run checked 17,000 scans.

## Baseline and what changed

All values below are emulated seconds, excluding emulator startup.
`clockbyte` is the saved signed-byte control used for the detailed
profiles. `fastmain` uses the merged uploads and matching generated
CPU and GSU sources. The data comes from the same scored boundaries.

| Scene | Original | clockbyte | fastmain | fastmain speed |
| --- | ---: | ---: | ---: | ---: |
| Before opening, guest 0–54 | — | 18.670 | 15.310 | — |
| Opening | 29.302 | 41.788 | 41.821 | 70.06% |
| Flyover, within opening | 11.847 | 16.866 | 16.899 | 70.11% |
| Title | 2.063 | 2.065 | 2.065 | 99.93% |
| Corneria route before scoring | — | 214.334 | 200.511 | — |
| Corneria flight | 14.975 | 28.633 | 28.633 | 52.30% |

Flight delivered 7.86 changes/s. The host matched the original for all
901 aligned counter, VRAM, CGRAM and page-pair samples. The DS matched
the host's watched state through tick 6010 and reported no monitored
fault through tick 7491. The scored DS window had 225 updates, 225
buffer flips, 226 distinct LCD hashes, zero black scans and the same
visible sequence as `clockbyte`. The two builds also matched all 411
opening, 145 flyover and 42 title hashes in order. The DS screen
comparison is against the other DS build. The original has a different
display size. Unaligned raster observations still differ.

[Fast boot](CARTRIDGE.md#integrated-fast-boot) fixed the false second
acknowledgment when a write to CONTROL unmaps the boot ROM during a
packet. It keeps gameplay lockstepped. Star Fox requests multibyte IPL
and ARM7 VRAM placement alongside sound RAM burst polling. The 8 KiB
reservation reduces decoded audio capacity. `FAST_BOOT=0` restores the
previous handshake and cache size. All seven sampled audio counters
matched, including zero queue stalls. Waveform parity and actual hardware
speed are unverified. Keep upload measurements separate from flight.

## Where to look next

Use the saved `build/measure/clockbyte-flight-budget.txt` and
`clockbyte-architecture.txt`. They are local artifacts. The original
profile saw **31.814 ms per guest tick** against a 16.639 ms budget.
These are exclusive modeled ARM9 costs from that profile, not a fresh
breakdown of `fastmain`. The modeled total was 30.456 ms. The remaining
1.358 ms of elapsed time was outside that accounting.

| Selected work | ms/tick |
| --- | ---: |
| Generated Super FX pages | 5.449 |
| CPU and Super FX scheduling | 4.966 |
| Super FX runtime and helpers | 4.875 |
| Compact CPU execution | 2.624 |
| Native CPU and compact helpers | 2.548 |
| Bus and mapped ROM | 2.077 |
| Polygon callback | 0.804 |
| Card reads in the game update | 0.025 |
| All modeled work outside the game update | 4.538 |

The 7.062 ms of modeled instruction refills are already charged across
these rows. The 3.626 ms checkpoint estimate is part of scheduling.
The suspected collision job's 6.096 ms spans generated CPU code,
helpers and scheduling. Super FX work is interleaved on ARM9. For
example, the 6.826 ms under `deferred_poll` is execution of Super FX
instructions. Charging that as idle wait would double count it.
See [nested timing](../tools/cadence/README.md#cpu-work-during-the-render-command).
Even a hypothetical free Super FX, runtime and polygon callback leaves
20.686 ms/tick in this accounting. A substantial CPU-side change is
needed alongside any drawing change.

### Recommended order

1. **Reduce scheduler work across proven CPU regions.** Start with
   [resumable CPU loops](../tools/cadence/README.md#resumable-cpu-loops).
   The compiler already captures the 30-block, 100-instruction rejection
   cycle at `$7E:5788`. The ten-byte object walk can write contact state.
   Keep every exit. Look for a smaller shared continuation representation
   and a cheap, bounded deadline test. Reuse the existing IR proofs in
   `internal/ir/clock_region.go` and both clock-window emitters. Preserve
   the next PC, register widths, elapsed guest cycles and any partially
   completed iteration. Force exits before an interrupt, I/O observation
   or device grant. Test a decline before the first side effect.
2. **Measure the effect before changing the graphics path.** The previous
   `CLOCK_WINDOWS=1` build `clockres` eliminated 2.35% of ARM9 steps but
   raised instruction misses by 9.06% and took 29.068 s in flight.
   `clockshare` took 29.502 s. Keep both as evidence. Inspect actual
   `fit.json`, `fit-final.json`, handler counts, section sizes and
   instruction misses alongside wall time. Running
   `sh tools/host/clock-windows.sh` after the matching host flight checks
   state and actual window use. A fit success alone can still fail at
   boot. The merged benchmark left 77,604 bytes of heap and used 32,416
   of 32,768 ITCM bytes.
3. **Test a separate GSU gather experiment.** Look at `guarded_loop.go`,
   `rom_stream.go`, `rom_pair.go` and `math_signed.go` under
   `internal/gsu/`. Link a counted index walk to an earlier producer
   through typed base, stride and field offsets. Preserve the R14 ROM
   latch, wrap, alias order, delay slot, memory stalls and exact resume
   point. Do not assume a complete run fits a grant. The broad guarded
   memory-loop trial was slower and remains off. See
   [its results](CARTRIDGE.md#guarded-memory-loops). Measure ordinary
   gameplay with observers disabled before adding any GPU diagnostic.

### If pursuing a GPU handoff

The [live camera probe](../tools/gpu/README.md#live-camera-space-submission)
captures camera-space coordinates before projection, then waits for the
guest's face selection and ink. It submits hidden geometry and still
executes all guest drawing. It did **not** speed up the game. That pair
was 29.502 s for its own CPU control versus 34.283 s with observation.
It staged 3,089 objects, observed 57,705 indices and submitted 14,461
faces in 225 lists. Command issue cost 0.075 ms/tick. The entire
diagnostic added 5.312 ms/tick. Per-index hooks can block normal fusion.

Prefer a compiler-generated observation at a proved gather boundary
and a bounded, resident-only check of the exact index range. Two
shortened snapshots accounted for 16 otherwise drawable faces. On a
miss, invalidation, unknown alias, unsupported primitive or queue overflow,
fall back without a blocking read. Confirm color, topology and visibility
at the later decision. Treat [the ownership notes](../tools/gpu/early-geometry.md#compiler-and-runtime-boundary)
and [isolated projection test](../tools/gpu/preproject/README.md) as
starting points. Keep probe costs and the eventual visible backend separate.

Suppressing writes changed **32 of 6,828** guest pixel reads and altered
guest VRAM. A visible backend needs exact reconstruction or proof that
each omitted write cannot be read, correct ordering with ordinary layers
and safe DMA behavior. [The sensitivity table](../tools/gpu/README.md#moving-the-handoff-before-projection)
estimates only 28.1% of the gap even if the named geometry and drawing
work disappears for almost free. This is an upper-bound scenario for
those functions, not a measured speedup.

## Reporting a new candidate

- Start with [the host and nested profiling commands](../tools/cadence/README.md#matching-super-fx-calls-to-arm9-time).
  Use fresh `intro-pc` and `flight-pc` directories. Archive the matching
  maps, counters, input and display CSVs and hashes under a unique prefix
  in `build/measure` before the next build. The local `fastmain` run
  has comparison CSVs. `clockbyte` has the detailed instruction profiles.
- Compare all 901 flight boundaries, the 226 ordered top-screen hashes
  for a behavior-preserving change, and the independent reference.
  For example, after a new flight on this checkout run

~~~sh
d=build/measure
awk -v a=4951 -v b=5851 -v expected=225 -f tools/gpu/compare-camera.awk \
  "$d/fastmain-flight-guest.csv" "$d/fastmain-flight-display.csv" \
  "$d/flight-guest.csv" "$d/flight-display.csv"
~~~

- Check new IR rules with synthetic cases covering both success and
  fallback, then run `go test ./...` in each changed Go repo. Run the
  portable runtime tests and DS checks from the respective
  repositories’ README files. For ARM7 changes include both packet suites, the lockstep
  test, VRAM section size and a listening test on hardware.
- Report original, control and candidate times with exact build options,
  RAM, guest windows, update counts and regressions. Treat a change
  near a single refresh cautiously. Save unfavorable results too.
  No physical DS result is established yet. Verify startup, audio,
  sustained play and transitions on stock hardware before claiming
  the goal is reached.
