# Camera-space DS projection probe

The DS geometry engine projected every tested camera-space vertex to within
one pixel of its original position. On this flight, sending XYZ instead of
XY cost an additional **0.0015 ms per guest tick**. Saving game time requires
eliminating guest work upstream. The opt-in diagnostic keeps the normal
game display and guest renderer active.

## Reproduce

Run from StarFoxDS with the stock timed melonDS interpreter in the usual
sibling checkout or set `MELONDS` to its executable. The smoke test uses
a synthetic tilted quad, two overlapping triangles and an empty picture.

```sh
sh tools/gpu/preproject/run.sh smoke
```

For the flight, use the clocked [host replay](../../cadence/README.md#clocked-replay)
and the same ROM as the Corneria control. The first script produces a
private header from host-side observations. If you already have that
header, just pass its path to `run.sh flight`.

```sh
(
    set -eu
    mkdir -p build/measure
    d=$(mktemp -d build/measure/camera.XXXXXXXX)
    trap 'rm -rf "$d"' EXIT
    sh tools/gpu/early-capture.sh "$d"
    sh tools/gpu/preproject/run.sh flight "$d/early-scene.h"
)
shasum -a 256 -c build/measure/flight-preproject.sha256
```

The DS runner compiles a temporary probe with a minimal ARM7. It runs
`--ram 0 --no-jit --arm9-cache timed` and deletes the probe and fixture
copy. Only a summary, a per-picture CSV and hashes remain under
`build/measure/flight-preproject.*`. Keep capture data private.

## What the DS does

[The submission code](camera.h) accepts signed camera XYZ triples,
face topology, ink and camera parameters. It has no screen coordinates
or reciprocal table. One projection matrix uses a homogeneous scale of
384, the least common multiple of the viewport half-width and half-height.
The DS divides by W to produce a positive-down perspective view. Camera
position and focal length come from the capture.

The probe makes three display captures per picture.

1. The XY control uses the original projected positions and decreasing
   depth per face to reproduce submission order.
2. The second XY control uses the same positions and the camera path's
   manual translucent list order. Blending and depth writes are disabled.
   Each flat color has its own polygon ID so identical ID suppression can
   only affect pixels already painted the requested color. This control
   must agree pixel for pixel with the first.
3. The XYZ path sends camera-space vertices. DS position tests check the
   matrix output separately. Integer viewport conversion in the diagnostic
   checks coordinates. Actual display capture checks rasterized pixels.

All three use flat low-nibble color indices and triangle fans. A unique
tag in the unused margin checks each swap. The runner rejects stale
images, asynchronous capture failures, bad matrix results and list errors.

## Corneria, ticks (4951, 5851]

The input covers 14,477 of 15,761 faces across 225 pictures. The other
1,284 faces needed guest clipping and remain outside both controls.
All 675 swaps passed. Both submission paths produced 20,376 triangles.
Two runs gave identical per-picture CSVs on the timed 4 MiB interpreter.

| Payload | Mean ARM9 submit, ms/picture | Mean through geometry idle, ms/picture |
| --- | ---: | ---: |
| Projected XY, 2 bytes/vertex | 0.2543 | 0.2550 |
| Camera XYZ, 6 bytes/vertex | 0.2602 | 0.2615 |

XYZ submission reached 0.3669 ms at p95 and 0.4006 ms at maximum.
Before sharing the geometry structs and list writer, the same image test
measured 0.2657 ms XY and 0.2809 ms XYZ, a 0.0038 ms/tick difference.
The tiny timing delta is sensitive to compiled layout.
Each measurement starts with cold, separately staged vertex arrays.
It includes matrix setup and geometry issue. It excludes staging, position
tests, the swap marker, scanout, display capture and guest execution.

Of 49,330 vertex inputs, 47,758 (96.81%) matched exactly. All were within
one pixel on both axes. The XYZ image lost 2,538 painted pixels, gained
2,509 and changed 2,500 other indices. No pixels leaked into the margins.
The 7,547 differences amount to 1.000% of the painted union and 0.0780%
of the full layer. The worst picture was tick 5145 with 128 of 1,809
painted pixels differing (7.08%).

**Scope.** This comparison isolates projection differences on the same
flat DS geometry. The [original coverage and color errors](../README.md#corneria-quality-and-speed-tradeoffs)
relative to Super FX output are separate. The fixture still uses later
guest decisions for face selection, topology, visibility and ink. A live
handoff must recover those decisions before skipping projection and must
preserve guest reads of projected values and pixel RAM, including RPIX
and DMA. These figures measure a standalone emulator workload. They cannot establish
live game speed or hardware timing.


## Hidden live list diagnostic

`make debug CAMERA_PROBE=1` uses [the ARM9 sink](live.h) in addition to
the existing guest rendering path. It requires the normal 2D hardware path
with sole ownership of the 3D registers, plus the existing polygon handler.
The adapter copies successful confirmations into a single queue across
GSU grants. `sf_camera_flush()` closes a picture on the ARM9 main thread.
The sink uses an identity modelview and directly programs textureless 3D
commands, leaving BG0, VRAM banks, timers, DMA channels and the display
capture unit alone. The hidden result is never blended onto either screen.

The queue holds 128 faces of 50 bytes each. Including state and the
56-byte counter block, ARM9 BSS grows by 6,480 bytes for this sink. The
adapter's separate early object snapshot is additional. Queue overflow
discards the pending picture. Busy geometry skips submission. A FIFO
space check before each fan leaves room for the final END and swap even
if the engine stops consuming commands. A partial hidden list is flushed
and counted separately. No code waits for geometry or for a VBlank here.

Read `g_sf_camera_gpu` as fourteen unsigned 32-bit words. Time uses the
existing `SnesDs_Clock()` (bus/64). Use differences between the same
picture boundaries, since counters include earlier scenes.

| Word | Meaning |
| --- | --- |
| 0–1 | Flush calls and faces accepted into the queue |
| 2–4 | Complete lists submitted, faces and triangles in those lists |
| 5–7 | Largest queue, rejected faces and queue overflows |
| 8–10 | Busy skips, FIFO truncations and observed GPU errors |
| 11–12 | Total and peak command submission ticks, including partial lists |
| 13 | Submitted lists later observed idle and drained without errors |

The last outstanding submission can remain uncounted at a checkpoint.
An idle observation is not an image comparison. The independent capture
above tests rasterization, and the running game still requires separate
state, image, cadence and audio checks.

A standalone 2D-mode driver fed the same 225 packets through the live
sink in the stock timed interpreter. All lists drained, the largest queue
held 97 faces and no geometry errors or skips occurred. An additional
stress check deliberately overflowed the queue and submitted twice
within one VBlank. Both drops were reported and all later packets drained.
