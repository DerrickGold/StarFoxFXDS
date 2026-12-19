# GPU3D

`GPU3D=1` (enabled by default) replaces the Super FX shape renderer,
launch PC `$01:AC1D`, with native code from power-on. The original program
is not in the cartridge: nothing falls back to it. The native renderer
([gpu3d.h](../../port/gpu3d.h)) walks the same object list, shape
commands, matrices and colour tables as the GSU program,
including the `$019E < 0` starfield (`$01:A8A6`). It sends flat-shaded
polygons, lines, rectangles and dots, textured faces and billboards to the
DS 3D engine ([gpu3d_run.h](../../port/gpu3d_run.h)). The DS 3D output
takes the place of SNES BG1 on DS BG0 through the `SNESDS_3D_LAYER` option
of snesrecomp-nds. Message text has its own native version
([text.h](../../port/text.h), below), as have the planets and pictures of
the map ([planet.h](../../port/planet.h)) and the clears of the picture
([picture.h](../../port/picture.h)). Every other launch PC runs as before.

## Who does what

The picture is a port of the original, not a copy of its pixels. The CPU
decides what is drawn and in which order; the DS geometry engine does the
arithmetic on points.

| Step | Done by |
| --- | --- |
| Object list, shape programs, level of detail, animation frames | CPU |
| Turning, moving, projecting and clipping points | DS engine: one matrix per shape (`G3Object`), points as the model's own bytes (`VTX_10`; `VTX_16` for shapes with 16-bit points) |
| Leaving out shapes beyond an edge of the picture | CPU, once per shape from its radius (`g3_outside`). The GSU tests every point, so it drops a few more |
| Which faces point to the eye | CPU, in model space (`g3_eye`, `g3_visibility`): six subtractions and nine multiplies per face, no transformed points |
| Painter's order (BSP nodes, depth-sorted lists) | CPU; a depth is worked out only for the points the shape sorts by |
| Ground dots and stars | CPU picks them, the DS engine places them |
| Colours, light, fill | CPU per face, DS engine per pixel |

The matrices copy the GSU's rounding: it rounds every turned point down,
so the translation carries half a unit, and byte points at scales below 3
use only the high bytes of the matrix.

Measured in the stock 4 MiB interpreter with timed ARM9 caches, the same
recorded Training input on both cartridges (12-18). "Before" projected
every point on the CPU; "after" also has the background tilt, which alone
costs 0.2 to 0.3 FPS.

| | Before | After |
| --- | ---: | ---: |
| Training, steering and firing, ticks 1160-8000 | 44.44 FPS | 49.33 FPS |
| The same, busiest part, ticks 2400-3600 | 41.14 FPS | 49.26 FPS |
| Training, no input, ticks 1160-2030 | 50.79 FPS | 54.77 FPS |
| CPU per 3D picture, render and submit | 8.9 ms | 3.8 ms |
| Launches left to the GSU program, steering and firing | 158 of 2798 | 48 of 3055 |
| Final free heap | 53,468 bytes | 29,340 bytes |

About 19 KB of the heap went to the renderer (ARM `-O2` code, larger scene
buffers), the rest to the tilt. Over 4,340 recorded launches the pictures
differ from the Super FX ones in 1.2 to 2.3% of the pixels, against 1.0 to
2.0% before. Board RAM after a launch is byte for byte the same in all
4,080 launches that both versions draw.

Paths not taken:

- Letting the DS engine cull hidden faces (`POLY_CULL_BACK`). Sending a
  hidden face costs more than the sign test, and the BSP needs the signs.
- Depth buffering in place of painter's order. The game relies on drawing
  order for decals and for lines on faces.
- Display lists kept per shape. The order, the visible faces and the
  colours change from picture to picture, so little could be kept.
- Dropping the duration model. The launch has to keep its length, or the
  game would update faster than the original.

## Textures

Textured faces (colour word bit 14, `$42 = $FFFF`: the Corneria gate
emblems, sparks) and billboards (objects with flag `$20`, `$01:CCA8`:
explosions, smoke, bursts) take their texels from ROM banks `$12` and
`$13`. Each byte holds two texels; the colour word's bit 7 picks the high
nibble. The texture table at `$03:8918` gives each texture's address, the
`(u, v)` sets at `$03:8A3E` a mask and one pair per corner. A bank and
nibble make one sheet of 256 x 128 texels (row = address bits 8-14,
column = address bits 0-7), so all textures are four sheets, 64 KiB at 4
bits per texel. At boot `sf_g3_textures` decodes the four sheets from the
player's ROM into VRAM bank D, which `GPU3D=1` takes from the ARM7 sample
cache with snesrecomp-nds's `SNESDS_3D_TEXTURES` (the cache keeps bank C,
128 KiB). Everything fits at once: there is no texture cache to evict.
`make debug GPU3D=1 GPU3D_TEXTURES=0` leaves both banks as before (256 KiB
sample cache); billboards, text and textured faces are then left out.

Measured on the emulated DS (`flight.sh`, `AUDIO_STATS=1` builds, 12-18):
the Corneria window takes 19.874 s with textures, against 19.674 s for
the renderer that left them out (explosions invisible) and 21.360 s
with `GPU3D_TEXTURES=0` (those launches still ran on the Super FX then). The 128 KiB
sample cache decodes 79 samples on that route against 54 with 256 KiB
(4 flushes against 1), with no change in starvation or mixer repairs;
see snesrecomp-nds PORTING.md. Audio has to be confirmed on hardware.

- A textured face is a `G3_TEXPOLY`: the corners in camera space and their
  sheet texels (texture address + `(u, v)`). The DS interpolates the
  texels in perspective; the GSU's span loop (`$A4D0`) is affine in
  screen space. Like the GSU (`$8E56`), a face with a corner behind the
  eye (clip code `$10`) is left out.
- A billboard is a `G3_SPRITE` in picture pixels: the GSU's size
  (`$BC << scale + 2 * radius`), projection (`$CDFA`), clamp to 240 pixels
  and left/right rejection, then a square of `mask + 1` texels from the
  texture's address scaled over it, the animation frame chosen by the same
  colour indirection as faces (`$46`).
- Texel 0 is transparent. The palette is CGRAM palette 7 at the flip, as
  for the flat colours: a new one goes into a ring of 16 texture palettes
  (bank G) for the next VBlank, only when the colours change.
- Each textured primitive takes its own polygon ID (48-63 in turn), so an
  overlapping textured one is not skipped; flat colours use IDs 1-47.
- The pace model does not count textured faces or billboards (as before),
  so the guest timeline and the host logs stay those of the untextured
  renderer.

A texel past the right edge of a sheet is clamped (the GSU carries into
the next row). A line that a colour table of another model gives a texture
is left out.

## Everything is drawn natively

The GSU program took 79 KB of the cartridge's Super FX pages, and any
launch that used it was slow. So `GPU3D=1` leaves it out
(`tools/build.sh` gives the Super FX generator every other entry), and
the native renderer has to draw whatever the game asks for:

- `sh tools/gpu3d/models.sh sf.sfc` ([models.c](models.c)) finds all 505
  shape headers of the ROM and renders each one near, middle and far, in
  six attitudes, with the object flags, animation frames and colour tables
  that the game uses. It takes seconds and fails if a scene is incomplete.
- Recorded launches check the pictures against the original
  ([bench.sh](bench.sh)).
- On the cartridge, `g_sf_gpu3d` counts launches, incomplete scenes
  (`incomplete`, `fail_bits`) and the objects left out (`skipped`). An
  object that runs past a limit of `G3Scene` is left out alone; the rest
  of the picture is drawn.

## The planets of the map

Three more programs draw on the mission map and in the zoom before every
stop: `$01:B807` turns a planet's map into a lit ball, `$01:CC59` scales
the picture of a stop that is not round, and `$01:CBF6` copies a 32 x 32
picture. [planet.h](../../port/planet.h) does all three natively and the
cartridge no longer holds them. Board RAM and the registers left behind
equalled the original's in all 20,000 random launches of each
([planet.sh](planet.sh)). The instruction count, which paces the game, is
a fit: -1.3, 0.0 and +2.9% in total, and at most 14% for one launch.

## The picture that stays empty

The game still clears the 224 x 192 picture at `$2C00` for every frame and
copies both halves to VRAM, 21.5 KB, although only message text and the
faces beside it are drawn there now. [picture.h](../../port/picture.h)
keeps the tile rows of each half that may hold anything. The clears
(`$01:B0CB` and `$01:B0E2`) touch only those, and the DMA compares only
those and the ones the last copy left (`g_sr_dma_rows` in snesrecomp-go).
Any other program counts as all rows, except five that were seen to leave
the picture alone in 41,000 launches of both host routes, and the face
(`$01:D15B`), which has a fixed size. So does any store by the CPU. The host
build checks every copy byte by byte and stops at a byte outside the rows:
none in 10,900 copies of the Training and campaign routes, which needed
23 to 29% of the rows.

## Text in the scene and on the screen

Objects with flag `$40` are lines of text that the 3D scene scales and
moves (`$01:CE92`): the credits before the title screen, and the number
when the ship flies through a ring. They are `G3_SPRITE`s of one character
each from the game's own letters, decoded at boot next to the textures.
Flag `$10` objects are sparks, and `$2B22` draws the target marker.

Messages are another matter. The GSU draws their letters pixel by pixel
into the old picture's memory, twice (a shadow, then the letters), and
does so again for every picture while the message is open: $01:B4EE and
$01:B529 in flight, $01:B509 in the briefing, 25,000 to 28,000
instructions each. `port/text.h` writes the same bytes a row of eight
pixels at a time. Board RAM and the instruction count equal the original's
in all 2,602 recorded runs (Training, the briefing and the first level).

The launch keeps its place in the schedule. It retires a number of Super
FX instructions, then stops with the guest-visible RAM results of the real
program in place: the right-half clear, the dot trail and starfield state,
the HUD flag and particle ageing. The pace sets the number:

- `GPU3D_PACE=model` (default): a duration fitted on the host from the
  scene size over the 3800 native launches of the Corneria and Training
  routes, `42270 + 187 vertices + 383 faces + 627 lines + 277/128 area +
  51 rows + 4975 culled objects + 9796 when the starfield ran`, plus
  `2900` for each face of a burst shape (fitted to 70 scenes). Over both
  routes together it is 1.000 of the measured count (Corneria 0.991,
  Training 1.005), with an rms error of 7.6% per scene. Area and rows
  need the polygons projected on the CPU, for this alone, so each launch
  measures every fourth polygon and adds the parts of the three launches
  before it. Estimates from face normals and depth instead were twice as
  far off (13.5% to 15%), because they do not see the picture's edges.
- `GPU3D_PACE=oracle`, `make debug` only: replays the count each flight
  launch retired in the host probe (`build/gpu3d/pace.csv`). It is a
  measurement aid and never ships.

The picture flip is the scanout whose raster interrupt swaps the picture
pages (`$4A`/`$4C`) and BG1's tile base, one tick after the guest reaches
phase 6 (`$18` on the controls screen). The launch finished at phase 6
is the one that flip shows. Its scene goes to the geometry engine at the
flip, with the colours CGRAM holds then and BG1's scroll. The next launch
often comes first, so there are two scene buffers (14.5 KB each): sending a
scene earlier made the CPU wait for the VBlank of the swap before it, 5 to
11 ms per picture in the intro. A swap in
the scanout's raster interrupt reaches the screen with the next tick's
frame, so the 3D swap is queued for that frame
(`SnesDs_VideoHwQueue3dSwap`), and the 3D picture, the HUD and the
backgrounds change at the same VBlank. `SF_GPU3D_FLIPS=1` on a host
replay prints each page swap and whether it came during the scanout. A third scene without a flip
shows the first at once (`early_swaps`). The 3D layer sits just behind BG1's
low half, which the library moves to DS BG3: what the game draws into the
picture after the 3D scene (comm-box faces) stays in front of it.

The layer turns off on a screen in another mode (the map and briefing use
mode 3) and for a flip to a picture that no `$01:AC1D` launch drew.

A shape that bursts (face mode `$48`, the distance) draws every face from
both sides, each moved along its turned normal and in height only upwards
(`$01:8FBD`). Such a `G3Prim` is `moved`: two more words hold the offset,
and the DS engine gets the shape's matrix again with the offset added.
 Dither is drawn as the average of the two
colours, or half alpha when one is colour 0. Launches per scene on the
two host routes: [scenes.awk](scenes.awk).

## Present on change

`PRESENT=1` (enabled by default) builds snesrecomp-nds
with `SNESDS_PRESENT_ON_CHANGE` (its PORTING.md, "Present on change").
The game changes its picture once per 4-tick update, so most ticks show
nothing new. A tick whose scanout shows the same registers, colours,
sprites and visible VRAM as the frame on screen is not converted or
published, and the next tick does not wait for a VBlank upload. The 3D
scene is the game's own drawing, so `sf_g3_show` asks for a present at
each flip and when the 3D layer turns on or off. Guest frames are capped
at the SNES rate (60.0988 Hz). The host replays do not change.

A late game does not wait for the display either: while a finished frame
still waits for its VBlank, the next ticks run without a picture of their
own (`SNESDS_PRESENT_SKIP_LATE`). A change of VRAM alone, such as the
shield meter a tick after the 3D picture, waits up to three ticks for the
next 3D picture (`SNESDS_PRESENT_DEFER_VRAM=3`).

`COARSE=1` (with `CLOCKS=1`) adds constant CPU block costs
([port/schedule.h](../../port/schedule.h)). On the timed 4 MiB
interpreter with the GPU3D flight flags, the Corneria window took
19.67 s, 16.81 s with `PRESENT=1` and 15.85 s with both (the original
takes 14.98 s). With `COARSE=1` the host replays move: two of the 225
window updates start one tick early or late, the phase order is the same,
and the window keeps its 225 updates and both end ticks.

## Gameplay timing

The [Corneria timing run](../host/CORNERIA.md#timed-4-mib-comparison)
uses the same eight Start presses and the same 225 updates in both builds.
These measurements use the stock 4 MiB melonDS interpreter with timed
ARM9 caches, JIT disabled and 17,000 display refreshes. The scored
interval excludes startup, audio loading, menus and approach.

| Configuration | Guest ticks | Flight time |
| --- | --- | ---: |
| Earlier build with the fast switches supplied manually | 4948–5846 | 15.861 s |
| Gameplay defaults with compiler `952fe29` and DS runtime `f819ea8` | 4948–5846 | 15.823 s |
| Original SNES reference | 6000–6900 | 14.975 s |

The host logs matched each other byte for byte. Against the original,
all 226 palette and page pair samples matched, and 203 of 225 update
intervals matched. GPU3D draws the scene outside guest VRAM, so the full
software reference check fails. Treat the table as timing evidence only.
The two DS timings are within 0.3% of each other. The pinned build left
4,444 bytes free in the final heap estimate. Its debug and release
cartridges contained identical ARM9 and ARM7 programs.

## Tools

Run from the game root with the build lock, after `make debug` (GPU3D=0
for `dev.sh`), `sh tools/host/check.sh` and `sh tools/host/corneria.sh`.
The host scripts allow GPU3D to omit the scene from VRAM. The flight
script still reports a failed full reference comparison as described above.

| Command | Purpose |
| --- | --- |
| `sh tools/gpu3d/dev.sh` | Host probe ([dev.h](dev.h)). Records every launch's retired instructions in `build/gpu3d/pace.csv`. The guest log must stay identical. |
| `SF_GPU3D_NATIVE=1 sh tools/gpu3d/dev.sh` | Also renders each launch natively and writes `build/gpu3d/scene.csv`: scene size, pixel match against the GSU picture ([raster.h](raster.h), textures sampled like the DS) and commit side effects; and `build/gpu3d/textures.csv`, one line per textured face or billboard met (drawn, behind the eye or left out) with its texture, sheet, origin, mask and size. |
| `SF_GPU3D_DUMP=1100,1150 ...` | Dumps RAM, VRAM and CGRAM of those launches into `build/gpu3d/dev`. |
| `SF_GPU3D_DUMP_TEX=25 ...` | With `SF_GPU3D_NATIVE=1`: also dumps every 25th launch whose native scene draws a billboard or a textured face. |
| `SF_GPU3D_ROUTE=campaign ...` | Replays the campaign route (after `sh tools/host/campaign.sh`); the CSVs start with `campaign-`. |
| `SF_GPU3D_BISECT=N ...` | Reruns launch N with each object unlinked to find what draws a difference. |
| `sh tools/gpu3d/oracle.sh build/gpu3d/pace.csv` | Writes the oracle table. `build.sh` calls it for `GPU3D_PACE=oracle`. |
| `awk -f tools/gpu3d/compare-host.awk base.log gpu3d.log` | Compares two host Corneria logs on the guest fields only. |
| `awk -v a=4951 -v b=5851 -f tools/gpu3d/compare-guest.awk ...` | `tools/gpu/compare-camera.awk` without the image check, for ARM9 flights. |
| `SF_GPU3D_CONTEXT=1 sh tools/gpu3d/dev.sh` | Writes `build/gpu3d/context.csv`: each launch's screen setup (mode, BG1 map, scroll, layers, colour math) and the other launch PCs since the last one. |
| `SF_GPU3D_LOG=file.csv sh tools/host/corneria.sh` (or `campaign.sh`) | With a GPU3D build: one line per launch, `launch,tick,mode,native,fail,prims,model`. |
| `SF_PPU_REPORT=1` on any host replay | Adds a `ppu tick=...` line per tick: phase, BG mode, BG1 map, tile bases, BG1 and BG2 scroll, main and sub screen layers. |
| `awk -f tools/gpu3d/scenes.awk route.log file.csv` | Complete and incomplete launches (with fail bits) per scene of the training or campaign route. |
| `SF_GPU3D_RECORD=f.rec SF_GPU3D_EVERY=1 SF_GPU3D_NATIVE=1 ...` | Records launches: board RAM, the Super FX picture and the instruction count. Player ROM data: never commit a recording. |
| `sh tools/gpu3d/bench.sh sf.sfc f.rec... >scenes.csv` | Renders recorded launches again and compares the pictures, in seconds. One line per launch with the duration model's features. |
| `sh tools/gpu3d/models.sh sf.sfc` | Renders every model of the ROM in many states; fails if one is incomplete. |
| `sh tools/gpu3d/one.sh sf.sfc [VIEWS]` | Draws every model of the Continue screen (`$01:840A`) at random angles and distances natively and with the original program, and fails if a model is left out. Edge pixels differ and are only counted. |
| `sh tools/gpu3d/planet.sh sf.sfc [LAUNCHES]` | Runs random launches of `$01:B807`, `$01:CBF6`, `$01:CC59` and the scene wipe `$01:D68B` natively and in the original programs, which it translates from the ROM itself, and compares board RAM and the registers left behind. |
| `python3 tools/gpu3d/gsudis.py ROM BANK:ADDR [count]` | Super FX disassembler for reading the renderer's paths. |

`make debug GPU3D=1 AUDIO_STATS=1` (measurement only) adds snesrecomp-nds's
`SNESDS_ARM7_PCM_STATS` counters to the shared header at `0x0233E000`:
sample cache misses, flushes by cause, peak use, decode time and peak ARM7
load. Dump 256 bytes from there with the runner's `--dump`.

A GPU3D flight changes the display hashes, so `tools/cadence/pictures.awk`
rejects it. Score the run with `tools/cadence/flight.awk` directly. With a
GPU3D image, `flight.sh` also dumps `g_sf_gpu3d`, the prototype's
counters, to `build/measure/flight-gpu3d.bin`.
