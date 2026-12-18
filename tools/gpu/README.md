# Super FX polygon experiment

The DS can draw the projected vertices cheaply, but the edges differ from the
Super FX rasterizer. Quads made from the original horizontal runs reproduced
the sampled color indices exactly with an 8×8 checker texture. They still need
the game’s edge walker and much more ARM9 submission time. These probes use the software path. Set `PERFORMANCE=0` before adding
individual experiment flags. The gameplay build uses the [3D renderer](../gpu3d/README.md).

## Corneria quality and speed tradeoffs

After the [clocked build and host checks](../cadence/README.md#clocked-replay),
run these from the game root. The long host log is optional. Omit
`SF_EXTENDED_LOG=1` to stop after 6,010 ticks.

```sh
sh tools/gpu/fans.sh
SF_EXTENDED_LOG=1 sh tools/gpu/dependencies.sh
```

The first command captures all polygon lists for guest ticks (4951,5851]
by observing the original LOOP/PLOT and vertex entry. Both observers
decline replacement. All 6,010 host reports must equal the ordinary run.
It builds a temporary geometry diagnostic under `build/gpu`, runs it
in the 4 MiB timed interpreter and deletes it. Only the summary and
per-picture CSV under `build/measure/flight-fans.*` persist. The captured
geometry stays local. To use a different copy of the same emulator set
`MELONDS` to its executable.

The 225 pictures contain 15,761 faces, including 4,611 with different
even and odd color indices. The original emitted 176,794 rows and
1,148,345 pixel writes. The largest picture needed 99 faces and
154 fan triangles. Across the whole window 412 triangles had zero
area. A marker in the unused margin verifies each swap. Both runs of
the ten-method diagnostic produced identical per-picture CSVs. All
2,250 swaps passed, including the two exact coverage controls.
Timings below use this diagnostic throughout. Its layout differs from
the earlier six-method build.

| DS method | Primitives | Mean ms/picture | p95 ms/picture | Missing | Extra | Different nonzero color |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Flat triangles | 22,546 | 0.380 | 0.518 | 99,101 | 53,913 | 154,140 |
| Checker triangles | 22,546 | 0.465 | 0.638 | 105,580 | 41,868 | 109,243 |
| Right edge +1, flat | 22,546 | 0.620 | 0.843 | 65,941 | 60,230 | 143,380 |
| Right edge +1, checker | 22,546 | 0.707 | 0.964 | 72,504 | 47,314 | 93,568 |
| Right edge and tips +1, flat | 22,546 | 0.631 | 0.859 | 62,891 | 60,005 | 139,167 |
| Right edge and tips +1, checker | 22,546 | 0.718 | 0.980 | 69,671 | 47,289 | 90,491 |
| Exact strips, flat | 96,583 | 1.522 | 2.128 | 0 | 20,216 | 114,079 |
| Exact strips, checker | 96,583 | 1.832 | 2.570 | 0 | 0 | 0 |
| One-pixel strips, flat | 83,265 | 1.408 | 2.000 | 7,436 | 28,400 | 115,883 |
| One-pixel strips, checker | 83,265 | 1.675 | 2.372 | 7,454 | 8,495 | 3,753 |

Each entry measures ARM9 command submission. Strip times include the
merge loop on the DS. Time through geometry idle was less than 0.001 ms
higher on average. CPU preparation of the original vertices or span
lists, texture preparation, display timing and capture reads are outside
that interval. The 3D engine draws during scanout. The benchmark cannot
measure a full game frame or contention with game activity.

Differences refer to the original checker reference. The denominator
for missing coverage is 969,311 nonzero polygon pixels after overdraw.
Flat triangles omit 10.22% of those pixels. The one-pixel rule preserves
exact runs below five pixels wide. Wider runs may merge with consecutive
same-ink rows only when **both** endpoints stay within one pixel of the
first row. This preserves thin details while trading small edge differences
for fewer commands. With checker colors it misses 0.77% of painted pixels
and changes 2.01% of the union of the painted areas. The full-surface
difference is only 0.20%, since much of the layer is empty. Exact flat
strips match every pixel of the separately flattened reference.

The original spans include the right endpoint. The two triangle probes
move vertices on the rising chain of each projected face one pixel
to the right. The second also moves the shared tips. Both use only the
ordered vertices and ink. Edge detection runs on the ARM9 inside the
timed interval. Extending the tips reduces missing checker coverage
from 10.89% to 7.19%, with 47,289 extra pixels across the 225 pictures.
The diagnostic tags are palette indices. A disagreement need not
correspond to a visible color change in the final composition.

Allowing a one-pixel error on checker strips saves 0.158 ms per picture,
or 0.039 ms per guest tick. Flat triangles save 1.452 ms per picture
over exact checker strips, or 0.363 ms per guest tick. The larger
quality trade recovers only about 2% of the current time gap even if
everything else stays unchanged.

### Guest read dependencies

The second command replays the original code with a host-only switch to
suppress just the marked pixel writes. It preserves the grant boundaries
and verifies every skipped coordinate and color. The control agreed with
all 10,200 ticks of the long run. No speed numbers come from this test.

- Suppressing 1,148,345 writes changed 32 of 6,828 in-window RPIX values.
  The first was at (144,169) at tick 5286. The GSU status and register
  checks diverged at tick 5730. The 49,038 reads across the full run had
  identical positions and counts. No later read differed.
- Keeping the first eight columns still changed the same 32 reads.
  Setting `SF_KEEP_BOTTOM=32` to retain the bottom four tile rows as
  well happened to cover these reads on this input. All three variants
  still changed guest VRAM on 905 ticks. No geographic exception is
  enabled in the game.
- CPU registers, WRAM and the non-display GSU RAM checks matched at tick
  boundaries. These samples cannot rule out other uses between samples
  or on untested routes. A renderer that omits CPU pixel work needs to
  recover it on demand for every guest reader, including RPIX and DMA.
  A visual tolerance applies only to the final displayed polygons.

### Who reads the drawn pixels

`sh tools/gpu/readers.sh` (host only, after the clocked build and host
Corneria check) tags every bit of board RAM with its last writer and
classifies every read. It always uses the normal drawing path and must
reproduce all 6,010 host ticks first. `build/host/readers.csv` keeps the
per-tick counts. "Polygon" pixels come from the hook or from the
compiled LOOP/PLOT at `$01:A75C` when the hook does not take a face; the
address only labels the measurement. Flight window (4951,5851] and the
whole replay:

| Reader of the picture area | Window | Whole replay | Saw polygon (hook) pixels |
| --- | ---: | ---: | --- |
| DMA to VRAM ($2118) | 225 × 21,504 B | 31.6 MB | 717,212 (617,532) B in window, every picture |
| RPIX | 6,828 | 21,231 | 32 (28) on 20 ticks, 5286..5812; 805 (767) overall |
| Super FX loads | 0 | 216,760 B | 10,148 (5,448) B at phase 00 ticks 186, 793, 1727, 4087 |
| CPU bus reads | 0 | 11,266 B | 284 (284) B at tick 1721 |
| VRAM reads ($2139/$213A) | 0 | 640 at tick 2830 | not attributed |

In the window the hook drew 946,389 visible pixels, the compiled polygon
loop 201,651 (the hook takes 82% of polygon pixels), other spans 100,109
and scalar PLOT 61,019. Other pixels land on polygon pixels 7,714 times
(217 ticks), polygon pixels on other pixels 2,122 times (269 ticks). One
polygon layer above or below a layer of the other plots therefore
misorders at most about 34 or 9 pixels per picture. The 32 polygon RPIX
reads match, in count and first tick, the 32 values that changed when
the dependency run above suppressed polygon writes. No proof that
skipped polygon pixels go unread is possible on this input.

### What the game reads back from the renderer besides the picture

`sh tools/gpu/readback.sh` (host only, same prerequisites) extends the
census to all board RAM and to launches: every byte carries the launch
PC (or CPU, DMA) that wrote it last, each value outside the picture is
followed until it is overwritten, and CPU reads of `$3000-$303F` are
tagged with the launch that left the byte changed. It must reproduce all
6,010 host ticks first. `python3 tools/gpu/readback.py report
build/readback/census` prints the tables. `readback.sh scramble MASK...`
rewrites Super FX registers and flags after every STOP of `$01:AC1D`
(or at its launch with `SCRAMBLE_AT=launch`) and compares the host log
and the per-tick WRAM, OAM and CPU registers with the census run.
Addresses only label the measurement.

On this replay, in flight, only the picture DMA and the STOP handshake
(GO polled at `$7E:4F3A`, SFR read as a word by the IRQ handler at
`$00:010C`) use the renderer's results. Its 3,000 bytes outside the
picture are read only by later renderer launches. Scrambling all of
R0-R15, Z, C, S, V, PBR, ROMBR, RAMBR, CBR, COLR, POR, ROMDR and the RAM
address latch after every STOP changed nothing but `$01:81AA`'s saved
copy of R14 at `$04C4-$04C5`, which it only reads back to restore R14.
The same scramble at launch changed nothing at all. Before the flight,
`$01:A861` reads `$019E-$019F` and a CPU loop at `$02:E2BB` sweeps all of
`$1000-$2FFF`.

### Measured upper bounds on the DS

`GPU_BOUND=1` (debug, `POLYGONS=1`) keeps the walker, instruction count
and registers but drops the hook's rows. `GPU_BOUND=2` also leaves VRAM
stale for uploads from the picture area (runtime diagnostic
`SNESRECOMP_DIAG_SKIP_GSU_VRAM_DMA`), so the picture is never converted.
Both are diagnostics with wrong images and changed guest VRAM and RPIX,
never a renderer. Without `GPU_BOUND` the cartridge and ELF stay
byte-identical to the control.

| Same control flags, one flight each | Corneria | Saved | Gap |
| --- | ---: | ---: | ---: |
| Signed byte control | 28.633 s | | |
| `GPU_BOUND=1` | 27.781 s | 0.852 s | 6.24% |
| `GPU_BOUND=2` | 27.212 s | 1.421 s | 10.40% |

Both keep all 901 guest watch boundaries and the host/ARM9 scoreboard
through tick 6010. Bound 2 needs `tools/cadence/flight.awk` on its guest
CSV, since `pictures.awk` rejects its 24 distinct pictures. Modeled
ms/tick removed by bound 2: hook rows 0.652, walker row arrays 0.109,
picture upload compare/copy 0.392, picture tile conversion 0.237. The
walker itself (0.695) stays. The fit placed 79 instead of 75 primary
packed handlers in the space of `sr_gsu_plot_rows`. The hook covers
82% of polygon pixels. The rest, from faces it declines or leaves at a
grant boundary, still draw through the compiled loop in both bounds.

These bounds pay nothing for submission, ordering, reads or the other
pixels. Subtracting just the measured flat-triangle submission leaves
9.77% of the gap; exact checker strips leave 7.38%. Moving the hook's
drawing to the 3D engine therefore cannot reach 10% of the gap here.

## Run the probe

Run from the StarFoxDS root with the same local ROM, toolchain and pinned
submodules as the [game](../../README.md). Set `MELONDS` to the stock timed
interpreter executable if it is outside the usual sibling checkout. Use the
same `ROM` setting for generation and capture.

```sh
make regen
sh tools/gpu/run.sh 254
sh tools/gpu/run.sh 986
```

A previous `make debug` also supplies the generated inputs. The script builds
an isolated host runner, records the requested guest tick, links a small
ARM9 probe with the minimal BlocksDS ARM7, and runs it with `--ram 0 --no-jit
--arm9-cache timed`. The probe reads genuine DS 3D output via display capture
in melonDS. All fixture data, the throwaway probe cartridge, `host.log`,
`report.bin` and `polygons.png` stay in `build/gpu/`. Each run replaces the
previous sample. Keep the generated geometry and binaries private.

## What was measured

The host observes two marked addresses in the US revision 2 intro. At
`$01:A681` it records the projected vertices before scan conversion. At
`$01:A75C` it observes each original LOOP/PLOT pair, preserving order,
transparency and alternating color nibbles. Both callbacks decline replacement.
The references start with an empty 224×192 surface and include only this loop's
writes. The DS tags palette indices with distinct RGB555 values so identical
palette entries cannot conceal a mismatch. The screenshot shows these tags.

Triangle fans use the original vertex lists in painter order. A separate
control converts each nontransparent horizontal run to a quad and merges
consecutive identical runs on adjacent rows. Flat draws use each color's low
nibble. Textured draws select one of 256 repeating 8×8 RGBA textures, keyed
by the full color byte and anchored to the pixel grid. The script checks
that flat quads match the flattened scalar reference and checker quads match
the dithered scalar reference. It reports fan differences separately.

The ARM9 timer measures CPU command submission and the interval from the same
start through geometry idle. Each mean excludes the warm-up pass and uses
12 subsequent passes. Texture initialization, VBlank, scanout and pixel checks
are outside both intervals. The renderer fills pixels during scanout. These
figures cannot establish standalone fill time or a game frame rate.

| Guest tick | Draw method | Primitives | Submit ms | Through idle ms | Different indices vs original |
| ---: | --- | ---: | ---: | ---: | ---: |
| 254 | Flat fans | 57 | 0.173 | 0.174 | 516 |
| 254 | Checker fans | 57 | 0.217 | 0.218 | 512 |
| 254 | Flat quads | 282 | 0.815 | 0.816 | 141 |
| 254 | Checker quads | 282 | 1.068 | 1.068 | 0 |
| 986 | Flat fans | 160 | 0.506 | 0.507 | 1,370 |
| 986 | Checker fans | 160 | 0.627 | 0.628 | 1,370 |
| 986 | Flat quads | 968 | 2.678 | 2.679 | 7 |
| 986 | Checker quads | 968 | 3.547 | 3.548 | 0 |

Tick 254 had 44 faces, 311 spans, 1,289 PLOT calls and 1,021 painted pixels.
Tick 986 had 120 faces, 1,861 spans, 24,465 PLOT calls and 19,718 painted
pixels. Coalescing brought both span lists under the 6,144-vertex limit.
The probe skips the span control when even the merged list exceeds 1,536
quads. Neither sample reported an overflow or color-buffer underflow.

## Flight budget

The [clocked stock build](../../docs/CARTRIDGE.md#reproducing-the-split-automatically)
took 32.411 s for 225 updates in Corneria. The original-speed reference
takes 14.975 s. An update averages four guest ticks. The measured gap
is 19.373 ms per guest tick, or about 77.5 ms per picture.
Use the [ARM9 cost report](../cadence/README.md#clocked-replay) on
the same `clocksplit` symbols and sites with `-v referenceSeconds=14.975`.

| Exclusive modeled ARM9 work | Flight ms/tick | Opening ms/tick |
| --- | ---: | ---: |
| PLOT, spans, pixel rows, commit and flush | 1.734 | 1.983 |
| Polygon walker, slopes, region offers and RPIX | 1.141 | 0.971 |
| Sum of the two groups | 2.875 | 2.954 |
| Share of the original-speed gap if both were free | 14.84% | 30.55% |
| Shared VRAM DMA, tile conversion and video preparation, excluded | 1.858 | 1.791 |

These are subsets of the ordinary cost report. The 0.887 ms flight
polygon callback is already in the second row. The totals include work
outside accepted faces. They exclude inlined drawing within generated
pages. There is no measured in-game GPU speedup.

Removing every listed drawing cost at zero overhead would move
Corneria from 6.94 to about 7.54 pictures/s against 15.02. Keeping the
exact CPU edge walker leaves at most 1.734 ms/tick in the identified
pixel-write functions, about 9% of the gap before any submission,
synchronization or writeback. Neither calculation treats shared DMA
and video preparation as removable. Only part of that work concerns
the polygon layer.

### Checking the command count during gameplay

Run `sh tools/gpu/flight.sh` after the [clocked build and host
Corneria check](../cadence/README.md#clocked-replay). This host-only
probe observes PLOT, individual spans, row batches and RPIX. It forwards
each call once and counts rows inside a batch only at entry. It requires
the same 6,010 tick reports, including CPU, video, board RAM and register
checksums. `build/host/flight-pictures.csv` records one row per phase 06
picture in the scored interval. Ten updates span three ticks, 205 span
four and ten span five. A fixed four-tick window can mix pictures.

The probe counts nontransparent writes in the candidate 224 by 192
checkerboard layer. It joins contiguous equal-ink horizontal runs,
then adjacent rows with identical endpoints and ink, in draw order.
Pixel reads and unsupported operations break merging. These are estimates
of command demand. They include no vertex-buffer cost for other layers.

| Metric over 225 pictures | Observed |
| --- | ---: |
| Candidate pixel writes, including overdraw | 1,150,507 |
| Horizontal runs | 178,914 |
| Merged rectangles | 98,065 |
| Mean / median / peak rectangles per picture | 435.84 / 431 / 776 |
| Pictures over 1,536 rectangles | 0 |
| Other PLOT attempts outside the candidate format or bounds | 169,682 |
| RPIX reads | 6,828 |
| Reads at coordinates written earlier in that picture | 32 in 20 pictures |

The last count flags possible dependencies. It does not prove a changed
read value or cover reads through ordinary RAM and DMA.

Interpolating between the two checker-quad submissions gives
`1.068 + (435.84 − 282) × (3.547 − 1.068) / (968 − 282) ≈ 1.62 ms`
per picture, or about 0.41 ms/tick. If this saved every identified
pixel-write cost it would recover about 1.33 ms/tick, or **6.9% of the
flight gap**. That would give roughly 7.2 pictures/s. This optimistic
estimate omits extraction, synchronization, readback and unsupported
draws. The actual gain could be zero or negative.

### Earlier geometry work

To measure the work before the polygon hook, use the current game's
clocked debug build and its own matching profile. Use the uncompressed
directory after a fresh run or the archived directory containing
`profile.csv.gz` and `sites.csv.gz` before replacing the build.

```sh
sh tools/cadence/gsu-costs.sh build/measure/flight-pc >build/measure/flight-gsu.csv
awk -F, -f tools/gpu/geometry.awk build/measure/flight-gsu.csv
```

The [source profiler](../cadence/gsu-costs.sh) recompiles just the
generated GSU object with line information, compares disassembly and
relocations with the original, and checks the sampled ARM opcodes
against the linked ELF. The throwaway object never runs on the DS.
Compiler line tables approximate the owner of optimized instructions.
Shared tails may be associated with one predecessor. Scalar targets and
dispatch without a single owner stay separate. The address ranges below
only label measurements for this revision. They play no part in code
generation or placement.

| Guest operation and bank 01 case range | Corneria ms/tick | Included I-fill ms/tick |
| --- | ---: | ---: |
| Signed transform, 8938–8A4A | 0.403 | 0.226 |
| Projection and outcodes, 8A4B–8B80 | 0.488 | 0.241 |
| Face tests, 919A–9255 | 0.222 | 0.080 |
| Polygon commands and vertex gather, 8D14–8EB8 | 0.788 | 0.456 |
| Clipping, A010–A354 | 0.202 | 0.137 |
| Walker vicinity, A681–A783 | 0.375 | 0.230 |
| Shared page code | 1.530 | 0.715 |
| Other generated cases | 2.460 | 1.353 |

The rows sum to the 6.467 ms/tick of generated pages in `clockrestore`
before rounding. They exclude time inside separately linked helpers,
including the 2.875 ms/tick of drawing functions above. The transform
and projection cases together cost 0.891 ms/tick, about 4.6% of the
19.373 ms/tick gap. Counting face tests and clipping as well gives
1.315 ms/tick, about 6.8%. Those are workload estimates. A GPU path
would have to eliminate the whole corresponding cost to save that much.

For scale, removing the 1.315 ms plus the 2.875 ms of named drawing
functions at zero cost would recover about 21.6% of this gap. That
calculation leaves the command loop, assembly, shared dispatch, helpers
outside the named sets, and presentation intact. It measures sensitivity
to those functions only.

The signed transform wraps and truncates intermediate sums. The
projection uses a ROM lookup indexed by depth, signed fixed-point
multiplication, and a distinct near-depth path. It writes both the
projected coordinates and classification bits into guest RAM. The
game uses those bits to choose its face test and clipping paths before
the polygon walker sees a vertex list. Moving vertex math to the DS
would have to preserve these intermediate results and their availability
at every suspension. Polygon assembly and CPU-visible memory transfers
remain separate costs.

### Live camera-space submission

`CAMERA_PROBE=1` is a debug-only test of an earlier GPU handoff.
It keeps the existing image on the top screen. It also submits a
textureless 3D list without assigning any VRAM banks to the probe.
This measures the staging and submission work in a real guest execution.
It does not remove the guest's projection or pixel work.

1. The [read-only observer](early-live.h) snapshots transformed XYZ
   positions and a bounded index stream at the start of projection.
   A cache-only peek can retry smaller ranges. Failure discards the
   old generation. A miss cannot fetch a page or change guest timing.
2. The guest still selects visible faces and ink. During the gather,
   the observer verifies the staged indices, count, order, projection
   and clipping state. It offers an unclipped face to the GPU only if
   all checks pass. Snapshots contain no guest pointers.
3. The [DS list writer](preproject/live.h) projects signed XYZ with
   the hardware matrix. It has no screen-space input. A completed
   picture can span several ticks. A busy device or a full queue
   discards diagnostic work and the original renderer still runs.

The four observer locations describe this revision's buffers. They
are confined to the game's probe. No accelerated guest replacements
or game addresses were added to the compiler. This separation matters
because a later gather can choose different indices for identical input
streams and the guest reads its own pixels.

#### Reproduce in the timed interpreter

Use the existing [Corneria controls](../cadence/README.md#clocked-replay)
from the project root. Keep any CPU-only control as guest and display
CSVs. The probe reuses the regular debug cartridge path.

```sh
mkdir -p build/measure
SF_CLOCK_REPORT=build/measure/clocks.json make debug CAMERA_PROBE=1 \
    CLOCKS=1 CLOCK_LOOPS=1 CLOCK_WINDOWS=1 GSU_LAYOUT=1 GSU_MATH=1 \
    HDMA_STABLE=1 GSU_MASKS=1 GSU_BRANCHES=1 CLIP_HEIGHT=1 \
    GSU_CLUSTERS=1 GSU_EDGE_LOCALS=1
sh tools/cadence/boot.sh
sh tools/host/corneria.sh
sh tools/gpu/live.sh
```

Set `CAMERA_CONTROL=build/measure/clockshare-flight` on the last command
to verify the ordered LCD hashes and all guest watches against the
saved run of that name. Replace the prefix for another control. The
paired run below used the same clock window configuration **before**
restoring the placement of the shared checkpoint. For a new comparison,
build both sides on the same revision with identical flags, changing only
`CAMERA_PROBE`. The script writes `build/measure/camera` and checks the
cart, ELF, input sequence, host log and emulator hashes before scoring.

#### Observed on stock 4 MiB, JIT disabled

The 900-tick flight at guest ticks 4951–5851 used the eight recorded
Start inputs and the timed ARM9 cache. These numbers are emulated.
The probe image SHA-256 was
`d0d358485221c58d9d7bfa8089aa46973fe2002cc0b029dcde89f261fe5e7904`.

| Measurement | Result |
| --- | ---: |
| Objects staged before projection | 3,089 / 3,089 |
| Guest index visits | 57,705 |
| Faces queued | 14,461 / 15,761 |
| Clipping / other guard declines | 1,276 / 24 |
| Submitted lists / triangles | 225 / 20,344 |
| Peak faces per list | 97 / 128 |
| Busy, overflow, partial or GPU errors | 0 |
| Matched guest boundaries / ordered visible images | 901 / 226 |
| CPU-only control / hidden camera trial | 29.502 s / 34.283 s |
| Extra time per guest tick | 5.312 ms |
| Timed command submission per tick | 0.075 ms |

The GPU timer measures CPU command issue. It excludes staging, observer
calls, rasterization and cache displacement. The unassigned difference
cannot be attributed to any one of those costs. All 225 lists were
subsequently observed idle. Only the unchanged 2D layer was captured
in this live run. The [separate camera probe](preproject/README.md)
compares the actual 3D output to a flat XY control. That host fixture
admits 14,477 faces. Replaying the live observer on the host with
resident ROM produced 14,477 accepted and 1,284 clipped faces.
With the DS cache of 42 × 4 KiB pages, 24 gathers exceeded their
early snapshots on two objects. At tick 5340 this affected two drawable
and eight clipped faces. At ticks 5612–5613 this affected 14 drawable
faces. That accounts for all 16 missing drawable faces and the smaller
clipped count. Both host runs matched all 6,010 guest reports. Keep the
original renderer for these cases. A miss never justifies a blocking
read or a missing guest write.

A separate host-only check retried the exact six-byte header and
index range at gather time using resident data. It required the count
and latched index to agree. All 29 cache-only checks succeeded and
restored the 14,477-face coverage with unchanged reports and the same
24 ROM loads during the flight. The measured DS trial above still
requires the early snapshot and does not use that later confirmation.

The current GSU hook stages a private register and pixel-state copy
before offering a replacement, even when the observer only reads it.
The next experiment should avoid the per-index observer calls and the
wide index snapshot. Prove the contiguous index interval from the
producer and gather, then validate it once per accepted face. Keep
guest clipping, visibility and presentation order intact. Removing
projection requires preserving the outcodes and RAM values subsequently
read by the guest. Removing drawing also needs a solution for
[readback and DMA](#guest-read-dependencies). A visible layer additionally
needs a swap tied to the actual accepted video commit.

Run the portable observer and bounds checks without any game assets.

```sh
mkdir -p build/.nds-tmp
(
d=$(mktemp -d build/.nds-tmp/test-camera.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
for f in early-geometry early-live; do
    cc -std=c11 -Wno-unknown-attributes -Wall -Wextra -Werror -fsanitize=address,undefined \
       -Isnesrecomp-go/runtime/include tools/gpu/$f-test.c -o "$d/$f"
    "$d/$f"
    echo "$f passed"
done
)
```

### Moving the handoff before projection

On the [signed byte control](../../docs/CARTRIDGE.md#signed-byte-reductions),
Corneria takes 28.633 s for the original 14.975 s of play. This is 225
picture changes over 900 guest ticks. The cost per new picture averages
127.26 ms on the timed stock DS interpreter. The original averages
66.56 ms. The port needs to recover 15.175 ms per tick or 60.70 ms
per new picture.

| Independent scenario on the same flight | ms/tick left | Gap removed | Picture changes/s |
| --- | ---: | ---: | ---: |
| Measured CPU renderer | 31.814 | 0% | 7.86 |
| Replace the pixel writers with flat triangles | 30.746 | 7.0% | 8.13 |
| Also remove all named walker, hook and pixel read costs | 29.697 | 14.0% | 8.42 |
| Also remove the six earlier geometry groups | 27.551 | 28.1% | 9.07 |
| Also remove the entire shared DMA and video preparation group | 25.710 | 40.2% | 9.72 |
| Make the entire main Super FX command free, excluding IRQs | 21.277 | 69.4% | 11.75 |
| Make all Super FX pages, runtime and polygon callback free | 20.686 | 73.3% | 12.09 |
| Original reference | 16.639 | 100% | 15.03 |

Only the first and last rows are runs. The triangle scenarios charge
the isolated flat submission cost of 0.0951 ms/tick. Moving before projection removes
2.213 ms/tick of named drawing work and 2.146 ms/tick from disjoint
generated code. The latter covers transforms (0.308), projection (0.436),
face tests (0.224), clipping (0.180), assembly (0.644) and walker cases
(0.353). It assumes free extraction, matrices, synchronization and read
recovery. The extra DMA/video row goes further by deleting another 1.841
ms/tick, including HUD, background and other work that still needs to run.
The last two hypothetical rows independently remove overlapping
work without charging for a replacement. Never add them together. Holding
the remainder fixed ignores changes to stalls, code layout and scheduling.
These estimates cannot establish a physical DS limit.

In the generated pages the multiply and multiply-accumulate instructions
(`mul`, `smulbb`, `smlabb`) account for 702,013 modeled cycles across
this flight, about 0.012 ms/tick. This excludes operand preparation, table
reads, fixed-point rounding, control flow and all code outside those pages.
The expensive part of a transform can be getting its data into and out
of the calculation.

The current polygon hook receives screen coordinates. A useful earlier
boundary would describe a complete object with its matrix, vertex sources,
indices and primitive order. The compiler could describe which outputs
must be available at each exit in portable terms. A DS backend could then
submit visual geometry as a display list. It would still need to supply
exact projected coordinates and clip bits used by game logic, recover any
pixels needed by guest reads or DMA, and decline unsupported operations
before changing state. See [guest read dependencies](#guest-read-dependencies).

The main command launched once per picture and spanned 38,917 grants.
Every launch crossed a guest tick. Replacing a launch with an immediate
result would change when data becomes visible. The next useful measurement
is the earliest consumer of each intermediate buffer between grants.
The existing CPU and Super FX scheduler costs another 4.966 ms/tick,
including 3.249 ms/tick in `cpu_trace_block_clocked`. Even eliminating
the entire Super FX group leaves a further 4.047 ms/tick to recover.
The CPU bodies, compact executor and dispatch together cost 5.841 ms/tick.

The [CPU overlap measurement](../cadence/README.md#cpu-work-during-the-render-command)
uses a separate debug image. It finds a substantial object-testing
routine running between launch and poll. Moving the handoff before that
routine could give the GPU time to run concurrently. Its CPU work cannot
be counted as a second rendering saving.

To reproduce with an archived profile, use its symbol list, compressed
profile and sites, grant archive, per-case GSU report and the matching
`flight-fans.csv` from the [isolated probe](#run-the-probe).

```sh
sh tools/gpu/early.sh build/measure/clockbyte
```

The script validates the grant archive, checks page totals and requires
the 225 matched picture submissions. The case labels and launch address
only classify this game's measurements. Keep the build hashes with the
profile because these checks alone cannot prove capture identity.

### Register forwarding flight estimate

The [register forwarding build](../../docs/CARTRIDGE.md#scheduling-and-register-transfers-across-regions)
averages 33.449 ms per guest tick, leaving 16.810 ms to recover. Its
pixel writers cost 1.161 ms/tick including work outside the eligible
faces. The estimates below remove that entire cost and add measured GPU
submission time, once per picture. The last estimate removes all
2.246 ms/tick of named drawing work including the walker and reads.
Only the CPU row measures an actual game run.

| Scenario | Time removed per tick | Share of gap | Pictures/s |
| --- | ---: | ---: | ---: |
| Measured CPU renderer | 0 ms | 0% | 7.47 |
| Exact checker strips | 0.703 ms | 4.2% | 7.64 |
| One-pixel checker strips | 0.742 ms | 4.4% | 7.64 |
| Checker triangles with right edge and tips extended | 0.982 ms | 5.8% | 7.70 |
| Flat triangles | 1.066 ms | 6.3% | 7.72 |
| Flat triangles replacing all named work | 2.151 ms | 12.8% | 7.99 |

All estimates ignore recovering data for guest reads and coordinating
the GPU with display and DMA. Even the most optimistic one falls short
of the original 15.02 pictures/s. The cartridge continues to use the
CPU path. A future GPU path can tolerate visible edge differences while
recovering guest-visible data before a read.

After `sh tools/gpu/fans.sh`, use the same profiled flight as in the
[cost report](../cadence/README.md). For a fresh, uncompressed profile
run the following before replacing the linked ELF.

```sh
dir=build/measure
shasum -a 256 -c "$dir/flight.sha256"
arm-none-eabi-nm -n -S build/game/game.elf | LC_ALL=C awk \
  -v referenceSeconds=14.975 -v fans="$dir/flight-fans.csv" \
  -f tools/cadence/costs.awk -f tools/gpu/estimate.awk - \
  "$dir/flight-pc/profile.csv" "$dir/flight-guest.csv" "$dir/flight-pc/sites.csv"
```

The estimate requires the 4951–5851 window, complete matching picture
lists and a passing exact checker control. Use a capture from the same
game run and host reference. The script cannot infer source identity
from picture numbers alone.

### Earlier flight estimate

On the [shared timing row build](../../docs/CARTRIDGE.md#shared-timing-rows)
the same 225 updates average 35.622 ms per guest tick. The gap is now
18.983 ms/tick. The per-picture draw census is unchanged. The following
estimates use the latest timing profile and the two isolated geometry
submission probes. The rows are alternative scenarios and cannot be added.

| Scenario | Time removed per tick | Share of gap | Estimated pictures/s |
| --- | ---: | ---: | ---: |
| Measured CPU renderer | 0 ms | 0% | 7.02 |
| Retain CPU edge walking, remove pixel writes and pay for checker quads | 1.737 − 0.406 = 1.331 ms | 7.0% | 7.29 |
| All named drawing helpers cost zero | 2.876 ms | 15.2% | 7.63 |
| Also make transform, projection, facing and clipping cases free | 4.113 ms | 21.7% | 7.93 |

The final row adds 0.324, 0.491, 0.215 and 0.206 ms/tick respectively
before rounding. The last two rows deliberately ignore feasibility and
command cost. The second row is optimistic even though the checker quads
matched the two isolated layers. There is still no end-to-end GPU result
or physical hardware verification. The reference here is 15.02 unique
pictures/s.

## Limits for live use

The host supplies prepared geometry and runs. A live renderer would still
pay for extraction, merging and guest-visible memory effects. In particular,
RPIX, shared RAM reads and the two DMA transfers must see the correct data
before the selected framebuffer becomes visible. Other PLOT sites, the BG1
map, border and HUD priorities, windows, sprites, color math, transparency
against other layers and physical hardware timing remain untested here.

The probe devotes bank A to readback and maps bank B as texture slot zero
for 32 KiB of checker textures. The normal renderer uses both banks for main
backgrounds. An in-game prototype needs an explicit VRAM allocation and
must keep ARM7 audio and any active BG layers intact.
