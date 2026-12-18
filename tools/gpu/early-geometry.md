# Early geometry handoff

The host observer captures **camera positions and a bounded index buffer
before projection**. It waits for the guest to choose a visible face and
its ink before emitting a camera-space packet. This proves where the data
comes from and how long it must remain available. The guest still projects,
clips, selects, rasterizes and retires every instruction on its normal
schedule. No game-speed saving is claimed here.

## Reproduce

Use the [clocked host replay](../cadence/README.md#clocked-replay) and the
matching local ROM. From the StarFoxDS root, with the existing generated
sources, host objects and `build/host/corneria.log` in place, run

```sh
(
    set -eu
    d=$(mktemp -d build/host/early.XXXXXXXX)
    trap 'rm -rf "$d"' EXIT
    sh tools/gpu/early-capture.sh "$d"
    sh tools/gpu/preproject/run.sh flight "$d/early-scene.h"
)
```

The first command runs the C11 packet tests, generates a private marked
GSU program, links the host observer in the scratch directory and compares
every host tick against the saved control. The second command uses the
[DS projection experiment](preproject/README.md). Run just the first
command for the host checks. Both use private outputs. The DS script saves
summary measurements in `build/measure`. Keep generated headers, raw guest
data and probe images local.

## Who owns which data

[early-geometry.h](early-geometry.h) is independent of guest addresses,
memory mapping, scheduling and the display API. A caller supplies one
slot per in-flight object. `early_stage` owns copies of transformed points,
wrapping translation and byte indices under a generation token.
`early_confirm` checks the token, primitive size, bounds, indices and
positive depth, then returns an `EarlyFace` with signed XYZ and ink.
A refusal leaves the output unchanged. Only the producer knows that
vertex order, clipping and visibility are valid.

One slot uses 2,572 bytes on ARM9. A face uses 50 bytes. A standalone Thumb
`-Os` compile of wrappers for both methods took 316 bytes of text before
library calls, observer code, buffering and rendering. The instrumented
[ARM9 observer](early-live.h) can decode directly into the slot to avoid
large stack temporaries. Keep publication of the generation token last.
The host C11 tests also ran under address and undefined-behavior sanitizers.

The [host adapter](early-capture.c) uses the following measurement labels
for this cartridge. They are outside the portable component.

| GSU boundary | What is available |
| --- | --- |
| `01:8A4B` | Snapshot input XYZ at stride 6, signed translation, center and a bank-bounded resident index window around R14 before the projection loop. |
| `01:8B57` | Observe the guest's group classification after projection. Used only by the host census. |
| `01:8D7E`, `01:8DE4` | Verify the selected index range, latched byte, remaining count and order. The guest supplies the source address, projected XY and classification bits for comparison. |
| `01:A681` | Confirm the primitive and ink after guest selection, with the original point order and no clipping. Record a camera-only packet for each accepted face. |
| `01:A75C` | Count actual guest PLOT work for each face on the host. |

[early-scene.awk](early-scene.awk) independently checks the live packets
against the original snapshot, then verifies the guest control positions.
For the selected inputs the guest projects with a Q15 reciprocal on even
depth, scaling coordinates and depth by 16 for the near path. The checks
match all 49,330 submitted positions exactly. Raw positive depth was
123–5,278, center (112, 96), positive Y down, focal length 256. The header
keeps control XY beside each packet only for the comparison pass.
The [GPU path](preproject/camera.h) receives no projected coordinates.
Changing a packet position or omitting a packet fails fixture generation.

## Corneria control

The clocked flight spans ticks 4,952 through 5,851 inclusive and 225
pictures. All 6,010 recorded host tick lines matched, including cumulative
GSU instructions, register and pixel-queue checksums, GSU RAM, VRAM, CGRAM
and the picture digest. These checks cover the reported fields, with no
claim about unobserved state or scenes. The camera header hashed to
`8ebea5c510c755623439c245c96a1f163e8014f0f229889d07b4741cca056d97`,
the same bytes used in the DS projection probe.

| Observation | Count |
| --- | ---: |
| Object entries and original points | 3,089 and 49,304 |
| All points inside, mixed classification, group rejected | 1,732 / 537 / 820 |
| Object entries spanning a grant before group classification | 1,182 |
| Object entries spanning a guest tick before group classification | 48 |
| Faces reaching the walker in a later grant than object entry | 10,334 / 15,761 |
| Faces reaching the walker in a later tick than object entry | 1,830 / 15,761 |
| Ordered unclipped faces confirmed | 14,477 / 15,761 (91.85%) |
| Faces requiring clipping and retained on the guest path | 1,284 |
| Rows in confirmed faces | 152,095 / 176,794 (86.03%) |
| PLOT operations in confirmed faces | 942,277 / 1,148,345 (82.06%) |

PLOT counts include overdraw. The supported fraction of those operations
does not measure the fraction of total frame time recoverable. The separate
DS comparison uses exactly the same subset for both submissions.

## What can be known before projection

[early-stages.awk](early-stages.awk) groups observations by ROM bank,
entry R14, command start and vertex count. The host captures at most 1 KiB
around the initial latch using `sr_gsu_peek_rom_stream`. It checks candidate
runs with a bounded count six bytes before the first index and all indices
inside the captured point list. All 57,705 later index bytes matched their
early copies. Offsets from the initial R14 ranged from −21 to +430.
Only 17,112 gathers were observed among 401,319 syntactically possible
starts. Syntax alone cannot choose a primitive.

There were 20 source keys. One key produced 310 different observed gather
sequences, including 273 among objects whose points were all inside.
133 of 159 drawn source addresses used multiple inks. In 29 objects the
classification word changed between the first group test and a later
gather. A single per-model display list would lose ordering, material,
visibility or clipping decisions.

The DS pager checks all participating pages before copying. A single
missing page rejects the full window without changing the cache. For the
clocked 4 KiB layout, 896 windows included a preceding page and 440
included a following page. The former accounted for 3,397 eligible faces.
Of 2,933 eligible faces in the latter, 483 fit within the page containing
the latch. These are address relationships, not measured cache misses.
The optional live observer retries narrower windows with at most six
non-faulting peeks. The final request starts immediately after the latch.
Only complete headers and runs inside the accepted subrange can qualify.
The host window includes backwards references. Forward-only selection
would need explicit fallback in other scenes.

## Compiler and runtime boundary

1. Discover the counted input walk, signed translations, paired Q15
   results, depth-dependent branch and per-point classification stores
   from the GSU region graph. Prove widths, wrap, clipping comparisons,
   aliasing and every live output. A depth lookup based on a newly written
   R14 needs a different proof from a sequential INC/GETB stream.
2. Link the producer to the later byte-index gather via RAM base, stride
   and field offsets. The generated guarded loops already represent the
   multiply-by-stride and paired word copy. Preserve their combined paths
   by emitting typed observations from the selected IR lowering. An
   instruction hook inside the loop can prevent its normal fusion.
3. Let the backend stage immutable input and consume only a confirmed
   range and material at the guest visibility decision. Carry a generation
   across grants and invalidate on writes, unknown aliases, missing pages,
   changed primitive order, clipping or queue exhaustion. Retain exact
   guest-side projection and flags for every consumer until the compiler
   proves them dead or emits an equivalent replacement at every exit.
4. Keep display submission separate from completing guest work.
   `SrGsuRegionHook` offers a synchronous, budget-bounded replacement.
   A declined offer cannot perform an irreversible guest operation.
   It can support this private observer, with no borrowed pointers retained,
   but cannot defer guest writes or retire a whole multi-grant object.
   A live display backend needs ordered composition with unsupported
   primitives, final-layer ownership and a way to preserve exact
   [guest pixel reads and DMA](README.md#guest-read-dependencies).
   The prior all-face suppression changed 32 of 6,828 RPIX reads. The
   safety of suppressing writes for this narrower subset is unproven.
