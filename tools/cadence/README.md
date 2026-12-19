# Star Fox cadence reference

Measure original-game pacing before comparing a DS implementation. This probe runs an unmodified US Rev 2 ROM (1 MiB, CRC32 `8FC4E6D0`) through a local [Snes9x libretro core](https://github.com/libretro/docs/blob/master/docs/library/snes9x.md). It requests 100% Super FX frequency, disables CPU overclocking and consumes audio without playing it. The core and ROM are supplied separately.

From the StarFoxDS root on macOS or Linux, point `CORE` at the local library for your architecture.

```sh
CORE=/path/to/snes9x_libretro.dylib  # use .so on Linux
mkdir -p build
cc -std=c11 -O2 -Wall -Wextra tools/cadence/cadence.c -o build/cadence -lz -ldl
build/cadence "$CORE" sf.sfc corneria
build/cadence "$CORE" sf.sfc attract
```

Append a new path such as `build/corneria.csv` to either run for a per-tick trace. The probe refuses to overwrite it. Each invocation starts from power-on. The attract route sends no input. The Corneria route holds player 1 Start for nine ticks at each zero-based index 300, 900, 1200, 1600, 2000, 2400, 3300 and 4000.

## Reference results

Snes9x 1.63 `185488c` on arm64 macOS reported 60.098811862 video ticks/s. A window from 6000 to 6900 compares the state **after** 6000 calls to `retro_run` with each of the next 900 samples. Rates use emulated time. These measurements establish a software reference and still need physical SNES validation.

| Route | Ticks | Game updates/s | Changed images/s | Changes to VRAM | Page changes |
| --- | ---: | ---: | ---: | ---: | ---: |
| Corneria route, title | 600–900 | 20.03 | 20.03 | 200 | 100 |
| Corneria route, lead-in | 4200–4800 | 11.72 | 11.82 | 234 | 118 |
| Corneria gameplay | 6000–6900 | 15.02 | 15.02 | 454 | 225 |
| Attract | 600–1200 | 14.42 | 14.52 | 420 | 144 |
| Attract | 1200–1800 | 11.72 | 11.62 | 276 | 116 |
| Attract, title | 2100–4500 | 20.03 | 20.03 | 1600 | 800 |

Corneria gameplay advanced [GAMEFRAME](https://github.com/mstan/StarFoxSNESRecomp/blob/main/docs/TRUE_WIDESCREEN.md) at WRAM `$7E:15BB` from 402 to 627. The 225 image changes gave 224 successive intervals. Ten took three video ticks, 204 took four, and ten took five. [The original three-phase design](https://arstechnica.com/gaming/2022/09/so-long-slowdown-new-hack-runs-snes-star-fox-at-up-to-60-fps/) sets a peak near 20 updates/s. Aim to match each scene's timing while keeping video and audio running at full speed. A fixed update rate would change gameplay.

The counter can reset at scene transitions. Count increments only inside the listed windows. The trace includes WRAM byte `$00` in decimal and little-endian words `$004A`, `$004C` and `$18BB` in hex. Page changes count transitions of `$004A`. Samples are taken once per tick, so short-lived intermediate states can be missed. VRAM changes count ticks with a changed 64 KiB checksum. Several transfers can contribute to one picture. Image changes compare consecutive full 256×224 RGB565 buffers without pitch padding. The counter and visible changes can fall on adjacent ticks.

| Final tick | Image CRC32 | VRAM CRC32 | WRAM CRC32 |
| --- | --- | --- | --- |
| Corneria 6900 | `27344a6b` | `402364f2` | `3a19a629` |
| Attract 4500 | `a531fe82` | `b2d99eb4` | `9ff948e7` |

The measured core library has SHA-256 `1143f14ceac6be6e94f78ab16270590bc415532f200db1f7fece66994b4ce3d5`. Treat other builds and core versions as separate baselines when timings or checksums differ.

## Boot and rendering checkpoints

Pass a new CSV path and an existing screenshot directory to record processor,
interrupt, background and palette state. Optional tick numbers select PNGs
from the core's RGB565 video callback. Use separate directories per route
because the same tick can have different pictures. Files are created without
overwriting existing data. Keep all outputs local.

```sh
mkdir -p build/reference-video/corneria
out=build/reference-video
build/cadence "$CORE" sf.sfc attract "$out/boot.csv" "$out" \
    147 197 222 266 300 400 500 800 1250 1800 2050 2076 2100 2200 2650
build/cadence "$CORE" sf.sfc corneria "$out/corneria.csv" "$out/corneria" \
    433 600 900 1100 4200 6100 6120
```

Detailed mode reads a version 12 save state after each video tick. It checks
the block sizes from the [Snes9x serializer](https://github.com/snes9xgit/snes9x/blob/185488c/snapshot.cpp)
and [PPU field widths](https://github.com/snes9xgit/snes9x/blob/185488c/ppu.h).
No save state is loaded or written to disk. With the core identified above,
the first ten columns matched a normal trace byte for byte across 4,500
attract ticks and 6,900 Corneria ticks. Other cores may use another layout.

Use the following no-input landmarks to diagnose boot before comparing
the precise tick counts. CRC32 values here represent full SNES buffers.
A cropped DS screenshot needs a corresponding crop and color conversion.

| Tick | Scene or boundary | Game frame | CPU PC | Image | VRAM | CGRAM |
| ---: | --- | ---: | --- | --- | --- | --- |
| 30 | CPU copying decompressed data | 0 | `02:E2BF` | `03a76217` | `d7978eeb` | `804af7be` |
| 147 | Two pairs of short horizontal lines | 0 | `03:BD97` | `89fe27ef` | `52afaafb` | `bfe05950` |
| 148 | Back to black, timer enabled | 1 | `06:82D4` | `03a76217` | `82e080fa` | `bfe05950` |
| 197 | First sustained picture, text rotating in | 13 | `7E:3B35` | `f93bee06` | `d21bccca` | `de224e34` |
| 300 | Nintendo Presents and stars | 39 | `7E:3B35` | `d33c161b` | `9a097d7c` | `61c6d525` |
| 400 | Formation of ships | 72 | `7E:3B92` | `10eabd80` | `5bfdf709` | `61c6d525` |
| 1250 | Ship above planet | 277 | `7E:4F3D` | `2cbf269e` | `8a310c1e` | `61c6d525` |
| 2076 | First dim title after counter reset | 15 | `7E:3B35` | `7956eb95` | `aabc39f4` | `acc0718e` |
| 2200 | Full title with Start prompt | 56 | `7E:3B92` | `9f250af7` | `1ab56529` | `acc0718e` |

The Start pulse at ticks 301–309 advances the Corneria route to the first
dim title picture at tick 433. At tick 600 the title is fully lit, with
image `f8d8140f`, VRAM `e782984d` and CGRAM `acc0718e`.

### Reading the samples

- The extra CPU and MMIO fields are hex except for IRQ line levels and H/V
  timer positions. CPU registers and line levels are instantaneous. The
  external IRQ remains pending with `SFR=$8006` at ticks 30–46 while the
  CPU masks IRQs. The H/V timer starts with `$4200=$31`, H=0 and V=207
  at tick 148. IRQ samples at `7E:3B35` and `7E:3B92` follow on ticks 149
  and 150. A pulse can fall entirely between samples.
- The video callback sees the picture before the end-of-tick state dump.
  The sampled `INIDISP` is frequently `$80` even on visible frames. Preserve
  the active display state before the timer handler blanks the lower lines.
- CGRAM is hashed as 256 little-endian words and OAM as 544 raw bytes.
  `vram_page0_crc32` and `vram_page1_crc32` each hash `$5400` bytes from
  byte offsets `$0000` and `$6000`. `BG12NBA` selects `$50` or `$53`
  respectively. `gsu_picture_crc32` covers `$70:2C00–7FFF` and
  `gsu_ram_crc32` covers `$70:0000–7FFF`. At tick 197 the picture hash
  `f37682b2` matches the completed VRAM page 0 at tick 198.
- `vram_5800_crc32` hashes `$800` bytes and `vram_e000_crc32` hashes
  `$2000` bytes. The first word and decimal count of distinct words on each
  32-word row at `$5F00` and `$5F40` help diagnose Mode 2 offset rendering.
  In the intro these rows select no horizontal adjustment and one uniform
  BG2 vertical offset. In Corneria the vertical row contains nine distinct
  values during ticks 6120–6159 and 6831–6870. The title uses Mode 1 and
  these rows have a different purpose.

## Compare the DS port to the original opening

Run `make debug PERFORMANCE=0` and `sh tools/host/check.sh` from the StarFoxDS root for this historical comparison.
Use the same build for the host log, the ARM9 ELF and the no-input
[stock 4 MiB timed interpreter run](../../docs/CARTRIDGE.md#scheduling-and-guest-work).
The runner needs `--guest-frame-pc` at `RtlRunFrame`, `--cache-counter` at
`g_sf` and `--guest-csv`. For example, with the ARM cross tools on PATH, run this from the project root.

```sh
entry=$(arm-none-eabi-nm build/game/game.elf | awk '$3=="RtlRunFrame" {print $1}')
counter=$(arm-none-eabi-nm build/game/game.elf | awk '$3=="g_sf" {print $1}')
test -n "$entry" && test -n "$counter" && (
  cd build/debug || exit 1
  ../../../melonDS-bigram/build-core/melonds-stock StarFoxDS.nds \
    --ram 0 --no-jit --arm9-cache timed --fast --headless --frames 9300 \
    --guest-frame-pc "0x$entry" --cache-counter "0x$counter" --guest-csv guest.csv \
    --display-csv top.csv
) && awk -f tools/cadence/score.awk build/host/intro.log build/debug/guest.csv
```

For a saved run, pass its matching host log and guest CSV directly to
`awk -f tools/cadence/score.awk`. The host log identifies scenes. Only the
ARM9 timestamp delta at 67,027,964 Hz measures elapsed DS time.
The script checks consecutive host ticks and emulator boundaries, the
guest counter, picture changes, phase, buffer order and GAMEFRAME.
Endpoints also require the reference VRAM and CGRAM checksums. These
checks establish comparable progress. They cannot prove that the DS
displayed each picture or that the two files came from the same build.

| Window | Port ticks | Snes9x ticks | GAMEFRAME | Reference seconds | Budget in ms per port tick |
| --- | ---: | ---: | ---: | ---: | ---: |
| Opening | 48–1272 | 197–1958 | 13–421 | 29.302 | 23.939 |
| Flyover | 840–1272 | 1246–1958 | 277–421 | 11.847 | 27.424 |
| Title | 1320–1444 | 2076–2200 | 15–56 | 2.063 | 16.639 |
| Overall | 48–1444 | 197–2200 | includes reset | 33.328 | 23.874 |

The opening and flyover start and end at phase `$04` before the counter
resets. The references are the US Rev 2 attract trace above. They have
408 and 144 picture changes respectively, averaging 13.92 and 12.15
changes/s. The historical 48–1276 and 842–1276 windows remain useful for
build comparisons. Their final tick crosses the reset and matches several
original samples. Use the separate phase-matched windows for speed.

`Speed` is reference seconds divided by emulated DS seconds. At 100% the
two builds take the same time to reach the next landmark. A faster result
still needs pacing checks. The title and overall rows appear when both
logs reach tick 1444. Overall includes the sound upload. Increase
`--frames` if the capture ends early. The script assumes the current
three-phase port schedule and rejects a changed cadence. Revalidate the
anchors if scheduling changes.

### Top screen

With the local runner's `--display-csv` flag the interpreter compares
the visible RGB values on the top screen after each display refresh.
For the no-input run above use

```sh
awk -v a=48 -v b=1272 -f tools/cadence/pictures.awk build/debug/guest.csv build/debug/top.csv
```

Use 840 and 1272 for the flyover. The report counts changes between
successive scans, distinct screen hashes and black scans. It also shows
the count with both endpoints delayed by one display scan. Partial
updates can increase the count. The runner ignores bottom-screen stats.
For gameplay follow the [Corneria procedure](../host/CORNERIA.md).

Compare all 226 phase-six samples after recording both runs.

```sh
awk -f tools/cadence/reference.awk build/reference-video/corneria.csv build/host/corneria.log
```

A mismatch returns a failing status. The checker reports the first
divergence in VRAM, CGRAM, page selection and update interval separately.
When both spans have the same tick count, the checker also compares every
aligned tick including the endpoints. A mismatch in GAMEFRAME, VRAM, CGRAM
or buffer pair fails even between phase-six samples. The diagnostic reports
phase and available Super FX RAM checks separately because the two recorders
sample at different scanlines. Host and ARM9 agreement alone cannot establish
original-game parity.

For an isolated host experiment on CPU, DMA and Super FX timing across
display interrupts, see [the IRQ probe](irq/README.md). Its scheduling
decoder and event logger stay outside the cartridge.

## Clocked replay

This reference comparison uses software rendering. `PERFORMANCE=0` starts
from the historical settings before selecting the clock and clipping options.

Use the matching local runtime and timed interpreter. Generate the detailed
`build/reference-video/boot.csv` and `build/reference-video/corneria.csv`
as above. Run each check from the StarFoxDS root. The intro command
currently returns 1 because its intervals diverge. Continue with the
independent flight check even if the intro reports that known difference.

```sh
mkdir -p build/measure
SF_CLOCK_REPORT=build/measure/clocks.json make debug PERFORMANCE=0 CLOCKS=1 CLIP_HEIGHT=1
sh tools/cadence/boot.sh
sh tools/host/check.sh
sh tools/host/corneria.sh
FRAMES=6700 sh tools/cadence/intro.sh
FRAMES=25200 sh tools/cadence/flight.sh
SF_EXTENDED_LOG=1 sh tools/host/corneria.sh 10800
awk -f tools/cadence/reference.awk build/reference-video/corneria.csv build/host/corneria-extended.log &&
  awk -v exact=1 -v requireThrough=8608 -f tools/cadence/flight.awk \
  build/host/corneria-extended.log build/measure/flight-guest.csv
```

To compare the [compiler graph experiments](../../docs/CARTRIDGE.md#scheduling-and-register-transfers-across-regions),
append `GSU_CLUSTERS=1` or `GSU_CLUSTERS=1 GSU_EDGE_LOCALS=1` to
the debug build. To use the [deadline and kernel trials](../../docs/CARTRIDGE.md#timed-loops-and-super-fx-operations),
also pass `CLOCK_LOOPS=1` with `CLOCKS=1`. This permits bounded repeated
CPU paths with stable entry costs. Run `sh tools/host/clock-loops.sh`
after the two host checks to compare them with reservations forced off.
Use `GSU_CYCLES=1` for closed loop components, `GSU_BRANCHES=1` for
paired branches and `GSU_MASKS=1` for bit-mask drawing. The
[region layout trial](../../docs/CARTRIDGE.md#region-layout-and-scanout-trial)
also uses `GSU_LAYOUT=1` for finer grouping and guarded returns and
`HDMA_STABLE=1` for stable scanline spans. These switches are off in this reference configuration.
See the [gameplay defaults](../../BUILDING.md#gameplay-defaults) for the normal build.
The host uses the generated Super FX C from this build. To count
actual transfers and cross-check the video, run these controls after
the regular host checks.

```sh
sh tools/host/work.sh
sh tools/host/work.sh '' '' flight
sh tools/host/pager.sh 4 168
sh tools/host/spans.sh
SF_CLOCK_REPORT=build/measure/clocks.json SF_CHECK_HEIGHT=1 SF_CHECK_GRANTS=1 sh tools/cadence/irq/cpu.sh
```

The default `FIT=1` lets the shared build driver derive the CPU executor
split from the program report and the initial trial link. Save the initial
decision from `build/fit/program.json.fit.json` if present. After a
rejected split also save `build/fit/program.json.check.json` and any
`build/fit/program.json.retry.json` for the smaller attempt. Keep
`build/game/fit.json` and the final map. Do not run `make regen` between
the cartridge and host checks. That target skips the ARM links.

Run the final extended check after confirming the exact Corneria host
reference. If `flight.sh` stops at the picture check, keep that failure.
For diagnosis, check the full host reference separately with the two
AWK commands above before interpreting the ARM9 watches. Neither check
can waive a failed display comparison. The additional display refreshes
cover the object initializer after tick 8,607. The scoring interval is
unchanged.

Both scores exclude initial audio loading. Each report lists elapsed
DS time from guest boundary zero to the first scored picture separately.
For Corneria that also includes the menus and approach. The flight score
uses only GAMEFRAME 402 through 627 at phase 06, with the original 225
updates taking 900 SNES ticks. The three 75-update splits help distinguish
a brief hitch from sustained slowdown. Display refreshes and the emulator's
host throughput do not count as game updates.

The clocked build pairs the generated timing header with the checkpoint
hints from the same generation. Both the host and the DS use the direct
cost table when its fields fit. The [phase probe](irq/README.md#opening-phase-timing)
compares the reference raster position with the host's estimated clock
at the write preceding each completed picture.

The JSON is optional for the timed replay. Keep it for the
independent [CPU check](irq/README.md). Both interpreter commands reuse the same debug cartridge in
stock 4 MiB mode with JIT disabled and timed ARM9 caches. Set `PROFILE=1`
on either command for site counts over the opening or the scored flight.
Use an empty profile directory each time. The scripts store replay
inputs, timing, top-screen hashes and SHA-256 manifests under `build/measure`.
Keep the relevant logs before replacing the single build.

Summarize an unarchived `PROFILE=1` run before the next build. Use
`flight` instead of `intro` for a controller replay.

```sh
name=intro
dir=build/measure
shasum -a 256 -c "$dir/$name.sha256"
arm-none-eabi-nm -n -S build/game/game.elf | LC_ALL=C awk -f tools/cadence/costs.awk - \
  "$dir/$name-pc/profile.csv" "$dir/$name-guest.csv" "$dir/$name-pc/sites.csv"
```

To compare drawing costs with the remaining time budget, add
`-v referenceSeconds=14.975` before `-f` for the 900-tick flight or use
`-v referenceSeconds=29.302` for the opening. The [GPU analysis](../gpu/README.md#flight-budget)
lists the included costs and the work that stays on the CPU. Use the
[flight estimate](../gpu/README.md#register-forwarding-flight-estimate) to combine
the profile with measured 3D submission costs.

Add `-v architecture=1` to inspect checkpoint and estimator costs together,
the indexed dispatcher separately from generated Super FX pages, and the
ROM latch helpers. This section combines execution inside and outside
`RtlRunFrame` and counts each executed 32-byte address range once per
scope over the entire window, including ITCM addresses. It measures code
coverage. It does not estimate how many lines must be resident at once.
Steps, reads, stores, instruction misses and modeled times are per guest
tick. The instruction and data read fill columns are parts of the modeled
time. Do not add them to it. Compare against elapsed time and guest work
before attributing a gain to code placement or fewer operations.
The second table splits steps into executed instructions at sites that
reported at least one read or write, executions at all other sites, and
skipped ARM conditions. An instruction at a memory site can transfer
multiple words. A forwarded guest value need not remove an ARM9 step.

The cost report requires complete profiler entries and returns and
checks the sum of site cycles against the model counter at both
boundaries. Elapsed time uses the ARM9 timestamp and can include stalls
outside the instruction model. The groups use exclusive symbol costs
inside `RtlRunFrame`. The CPU executor total includes the primary function
and any separate `sr_compact_wide` handlers. Native CPU bodies and compact
helpers, call and return code, the bus and ROM mapping are separate groups.
Use the step and instruction-miss columns to distinguish fewer operations
from improved locality. The columns count ARM9 instructions and misses
per guest tick. For profiles with fill counters, `I-fill ms` is time
charged for instruction-cache fills. `target ms` is the subset charged
at branch destinations. Both are already included in the modeled
time of the instruction fetching that code. A call can charge the
caller for a fill at its destination. Code inlined into a page counts
toward that page.
Unmapped sites contribute to the total. Save the matching sorted
symbols alongside each profile to compare runs without keeping old
binaries. For saved runs replace the dash with that run's symbol file.

For source-level Super FX costs, run the [geometry report](../gpu/README.md#earlier-geometry-work)
before changing the ELF, compiler or generated program. Compare its
page sum to the GSU pages row here. `000000` in the case CSV denotes
shared code in this build. The tool also accepts the opening profile.

The intro scorer finds the opening, flyover and title endpoints from
independent guest state. It checks all game counters, phase-six events,
VRAM, CGRAM, page changes and their intervals. Host pictures and original
pictures use different renderers, so compare their change counts. The
six direct ARM9 watches check game phase, counter, page pair, two fault
words and cumulative GSU instructions against the host. They cannot
prove DS VRAM or final pixel identity. Display hashes are sampled on
completed DS scans. Check the shifted window too, particularly at fades.

The no-input benchmark remains independent of the controller tests.
Two early nine-tick Start presses beginning at host ticks 90 and 120
separately leave all 650 opening reports unchanged. Fresh reference
runs also ignored early presses after ticks 232, 260, 261 and 262.
The positive test presses after the observed state at reference tick
300, the same landmark as the first flight pulse. The clocked host
reaches that state after tick 157 and displays the title at tick 229.
The reference reaches the first visible title at tick 433. These are
progress checks with different startup schedules.

See [clocked measurements](../../docs/CARTRIDGE.md#clocked-stock-comparison)
for timing, memory use and remaining discrepancies.

### Screening a speedup

For a complete timed profile add `-v budget=1` and the **matched**
`-v referenceSeconds=...` to the `costs.awk` command above. For example,
use this after the scored 900-tick Corneria replay with `PROFILE=1`.

```sh
dir=build/measure
shasum -a 256 -c "$dir/flight.sha256"
arm-none-eabi-nm -n -S build/game/game.elf | LC_ALL=C awk \
  -v budget=1 -v referenceSeconds=14.975 -f tools/cadence/costs.awk - \
  "$dir/flight-pc/profile.csv" "$dir/flight-guest.csv" "$dir/flight-pc/sites.csv"
```

The report checks the measured boundaries and the sum of modeled
cycles. It cannot verify that the reference time belongs to the same
route. Check progression separately. Each row changes one scope and
keeps the rest of the measured elapsed time fixed. The zero-cost column
shows how much time would remain if the entire scope disappeared.
The required speed factor is cost divided by cost minus the gap.
`insufficient` means that even removing that scope leaves no positive
time to execute it. Rows overlap, so do not add them. The model excludes
possible secondary effects on contention, scheduling and display timing.

### Matching Super FX calls to ARM9 time

Use the matching host and debug builds from the [clocked replay](#clocked-replay).
The timed interpreter needs `--profile-spans` and `--span-watch`. Run the host
accounting passes sequentially. They compare all ticks with their host
controls and retain ordered, nonempty grants in `build/host/*-grants.log`.
Keep the same ELF, runner, headers, replay window and host reports through
the final cost check. Start with fresh profile directories.

```sh
sh tools/cadence/grant-costs-test.sh
sh tools/host/work.sh
sh tools/host/work.sh '' '' flight
PROFILE=1 PROFILE_GSU=1 FRAMES=25200 sh tools/cadence/flight.sh
sh tools/cadence/grant-costs.sh flight
PROFILE=1 PROFILE_GSU=1 FRAMES=6700 sh tools/cadence/intro.sh
sh tools/cadence/grant-costs.sh intro
```

The opening still fails the separate original-speed reference check.
After a reported reference mismatch, inspect the replay log and run the
last command separately to diagnose the matched host and DS work.
Never count a successful profile join as a passing reference check.

`gsu-probe.sh` resolves the current step and device addresses from the
linked ELF and derives the field layout with the ARM compiler. The runner
observes the board PC, starting byte and GO bit at entry and caller
resumption without emulated loads. It follows LR, execution mode and SP
across nested calls. `grant-costs.sh` checks the recorded hashes, window,
timestamps, continuations, budget bounds and the ordered sequence of
tick, launch, retired count, start and STOP before applying host phase
labels. The default report requires complete launches at both boundaries.
Any unmatched grant invalidates the cost breakdown.

Outputs under `build/measure` include `*-grants.csv` by launch,
`*-grant-phases.csv` by launch and scheduling phase, the probe layout
and a checksum manifest. Times divide total ARM9 clocks by 67,027.964
clocks/ms and the number of guest ticks. In the phase report
`before_poll` indicates CPU overlap in guest time, `sync_poll` a
synchronous wait, `deferred_poll` a wait following overlapping work
and `after_poll` a later line grant. A call can contain many different
operations. Differences in cycles per instruction can reflect different
work, so they do not measure the penalty of a short grant in isolation.

The modeled time includes callees and cache fills. IRQ handlers are
reported separately. Elapsed time also includes interruptions, stalls
and exception entry. This breakdown overlaps the symbol and geometry
reports. Never add it to those totals or treat time in a poll as idle
time that can simply be removed.

For the saved local `clockkernels` controls, these checks rebuild both
reports in a temporary directory, verify the archived inputs and compare
the resulting CSVs byte for byte. They need neither a ROM nor a runner.

```sh
sh tools/cadence/grant-costs.sh --verify build/measure/clockkernels
sh tools/cadence/grant-costs.sh --verify build/measure/clockkernels-flight
```

The local archives pair the compressed `-pc/profile.csv.gz` and
`-pc/spans.csv.gz` with the guest CSV, probe descriptor, host request
table, compressed ordered grant log, result tables and `-grants.sha256`.
The measured runner fingerprint is historical. A later runner build
added IRQ reentry and ITCM watch guards. On that build the first
146 measured opening ticks matched all 938 original calls, including
72 calls interrupted by IRQs. The full `clockkernels` runs used the first
runner. The later `clocklayout` runs used the updated runner. To verify
those saved reports, substitute `clocklayout` for `clockkernels` in the
two commands above. Neither the archives nor the game data are distributed.

### CPU work during the render command

The [early GPU estimate](../gpu/README.md#moving-the-handoff-before-projection)
holds CPU work fixed. A separate experiment tested that assumption using
the existing `clocklap` debug image. Its 225-picture flight took 32.427
ms/tick. The faster `clockbyte` comparison above took 31.814. Keep these
runs separate.

The stock timed interpreter captured nested calls in three passes with
no cartridge changes. Each matched the original image, ELF, runner,
replay, guest boundary and screen records through 15,100 DS scans and
the full ARM9 instruction-site CSV for ticks 4951–5851. The join removes
the measured gap between each game update's return and the next entry,
then subtracts the Super FX slices inside each call. All rows below
include hardware IRQs. They subdivide costs already in the profile.

| Where the ARM9 was while the render wrapper was active | Modeled ms per guest tick |
| --- | ---: |
| Super FX execution inside the CPU job | 4.233 |
| Other Super FX execution inside the wrapper | 6.911 |
| CPU job including its own scheduling and helpers | 6.096 |
| Remaining wrapper work including polling and scheduling | 0.684 |
| Outside game updates while the wrapper was suspended | 2.130 |

Each of the 225 render calls crossed a guest tick. The nested CPU job
crossed a tick 74 times. Of 38,917 Super FX calls inside the wrapper,
36,998 occurred inside that CPU job. The measured Super FX total without
hardware IRQs agrees with the launch report at 11.008 ms/tick. In
particular, the 6.826 ms/tick under `deferred_poll` is Super FX work
executed when the CPU polls. Charging it again as CPU wait time would
double count it. The 0.684 row includes all the surrounding CPU work,
so it overstates the cost of polling alone.

The CPU call at `$7E:4F4C` is dominated by what appears to be object
contact testing. It walks records at a stride of ten bytes, tests
position differences against extents and can change both objects'
contact fields. In `build/host/flight-blocks.csv`, the candidate block
at `$7E:52D2` ran 20,796 times, the index advance at `$7E:578A` ran
24,343 times and the write path at `$7E:5766` ran eight times. The
render wait at `$7E:4F3A` ran 1,915 times. These are execution counts,
not counts of distinct pairs or confirmed collisions.

A separate check of ARM9 frame edges entering `cpu_trace_block_clocked`
found 332,916 of 845,865 entries (39.4%) directly from the job's
identified bodies. This includes the two shared intersections starting
`0ff129` and `05ad51`, shared region `18b7db`, function `fcfe08` and
bank 7E entries 4F55, 4F6E, 4FAD and 52C4. A count fraction does not
give a time fraction.

An earlier GPU handoff might overlap actual graphics with this CPU
work. It cannot discard gameplay writes. A separate compiler target is
the multi-block rejection loop. Prove bounds and alias behavior for each
read, preserve arithmetic widths and ordered exits, and combine timing
charges only up to the next device or interrupt deadline. The eight
visits are evidence for prioritizing the experiment. They must never
become an assumption in generated code.

To reproduce with the archived flight and the same linked debug image,
resolve the active symbols in the current ELF and site profile first.
These particular symbols identify the measured build. They never feed
generation or placement. The first three commands are only needed to
collect new spans. The last command reuses saved measurements.

```sh
r=build/measure/clocklap
sh tools/cadence/cpu-span.sh "$r" frame RtlRunFrame
sh tools/cadence/cpu-span.sh "$r" render sr_compact_function_37caeba93b352981f94fa0af
sh tools/cadence/cpu-span.sh "$r" collision sr_compact_function_fcfe087292ac46eafc8ca853
sh tools/cadence/cpu-overlap.sh "$r"
```

### Resumable CPU loops

`CLOCK_WINDOWS=1` also requires `CLOCKS=1 CLOCK_LOOPS=1`. It asks the
compiler to form a native body for a branching WRAM cycle. The original
packed and native continuations remain available on every exit. It is
an experiment. The standard release leaves it off.

The ordinary observer retires its previous block before charging the next
one. A window can settle those same edges in a local accumulator while
no interrupt, observer, coroutine switch or coprocessor grant is due.
The compiler checks the next block's direct-page range before each edge.
If a check fails, the owner publishes the pending PC, incoming widths and
elapsed time. The regular code enters that block at its ordinary marker.
The adapter never borrows time from a later grant. An active observer,
tracing, unsupported memory, a call or a stack operation keeps the
ordinary path. See the [host differential check](../host/CORNERIA.md#cpu-clock-windows).

The contact rejection cycle rooted at `$7E:5788` has 30 blocks and 100
instructions. It includes the tests beginning at `$7E:52D2` and the
advance through `$7E:578A`. Tracking an index through register transfers
made 30 blocks provable instead of nine. The helper has 33 resumption
labels including the three external exits. The stack-using contact arm
still runs normally. No addresses are supplied to the compiler to
select this cycle.

On guest ticks 4951–5851 the host observed 22,598 attempts and 21,125
accepted entries to that cycle. It followed 88,704 additional edges,
for **109,829 block heads**. There were 17,799 deadline exits.
The generated code contains other windows too. Across all windows
the counts were 22,654 attempts, 21,180 accepted, 93,550 internal edges,
17,800 deadline exits and 9,573,204 estimated internal clocks. These are
host coverage counts. They do not represent eliminated ARM9 instructions.
The checked and forced-decline paths each reproduced all 6,010 tick reports.

#### Repeat the CPU trial

Run in StarFoxDS with the original controls described under
[clocked replay](#clocked-replay). Use `CLOCK_WINDOWS=0` to reproduce
the configuration of the control. Archive existing profiles before
starting another run. The boot test matters even after a successful link.

```sh
mkdir -p build/measure
SF_CLOCK_REPORT=build/measure/clocks.json make debug PERFORMANCE=0 \
    CLOCKS=1 CLOCK_LOOPS=1 CLOCK_WINDOWS=1 GSU_LAYOUT=1 GSU_MATH=1 \
    HDMA_STABLE=1 GSU_MASKS=1 GSU_BRANCHES=1 CLIP_HEIGHT=1 \
    GSU_CLUSTERS=1 GSU_EDGE_LOCALS=1
sh tools/cadence/boot.sh
sh tools/host/check.sh
sh tools/host/corneria.sh
sh tools/host/clock-windows.sh
SF_EXTENDED_LOG=1 sh tools/host/corneria.sh 10800
PROFILE=1 PROFILE_GSU=1 FRAMES=6700 INTRO_HOST=build/host/intro.log sh tools/cadence/intro.sh
# The intro currently reports unequal reference intervals. Score flight separately.
PROFILE=1 PROFILE_GSU=1 FRAMES=25200 sh tools/cadence/flight.sh
```

#### Interpreting the results

All timing runs used the stock 4 MiB timed melonDS interpreter with the JIT
disabled. The 29.302 s original opening and the 14.975 s Corneria
flight are different scenes. The no-input intro excludes loading
through guest tick 54 and has the same unresolved interval differences
as earlier trials. Its elapsed times are diagnostic. Flight uses the
same eight Start presses, 900 guest ticks and 225 picture changes.
The separate [camera trial](../gpu/README.md#live-camera-space-submission)
has additional observation work and is excluded here.

| Build | Opening s | Flyover s | Title s | Corneria s | Flight ms/tick | Free heap bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `clockbyte` signed-byte control | 41.788 | 16.866 | 2.065 | 28.633 | 31.814 | 77,604 |
| `clockshare` first booting windows | 42.596 | 17.239 | 2.080 | 29.502 | 32.780 | 68,356 |
| `clockres` restored checkpoint placement | 42.096 | 17.121 | 2.065 | 29.068 | 32.298 | 68,100 |

An earlier link left 30,948 bytes and failed the 500-scan boot check.
It is excluded. Canonicalizing the order of continuations across owners,
sharing switches and limiting each candidate to 64 labels including
side exits recovered 37,408 bytes on the first booting link.

The `clockshare` build put a shared 696-byte `try_checkpoint` outside
instruction TCM after it gained a second caller. Earlier cost reports
could misclassify it as “Other”. The updated cost report includes
the helper and window operations in scheduling. `clockres` keeps the
ordinary 800-byte checkpoint inline in ITCM and places the 128-byte
window edge routine there as well. The fit pass selected 74 primary
executor handlers versus 79 in `clockshare` and 75 in `clockbyte`.
These are whole-image comparisons. The 0.434 s improvement over
`clockshare` includes layout and handler changes.

| Per guest tick, complete flight profile | `clockbyte` | `clockshare` | `clockres` |
| --- | ---: | ---: | ---: |
| ARM9 instruction steps | 815,829 | 807,941 | 796,693 |
| Instruction cache misses | 13,345 | 14,727 | 14,554 |
| Instruction refills, modeled ms | 7.062 | 7.797 | 7.707 |
| CPU and GSU scheduling inside the update, modeled ms | 4.966 | 5.706 | 5.043 |
| Clock checkpoint and estimator, modeled ms | 3.626 | 4.375 | 3.672 |

The clock row overlaps scheduling. The rows are not additive. Use the
current `costs.awk` for all three, including the corrected classification
of the outlined checkpoint. `clockres` retires 2.35% fewer steps but
incurs 9.06% more instruction misses than `clockbyte`. Its extra 0.645
modeled ms/tick in instruction refills exceeds the 0.484 ms/tick increase
in elapsed time. The effect of placement and the new work cannot be
isolated by subtracting those numbers alone. Keep the signed-byte build
as the speed control and clock windows opt-in. The next useful CPU test
is reducing the active size of the clock edge and resume machinery
while retaining all the exit labels and full scheduling checks.

The final `clockres` debug image SHA-256 was
`11165d034e7d326060672a3f4228d9d06df60156cabc55213b4ac26d1b6e8260`.
The host and ARM9 watches agreed through tick 10,800 and no monitored
fault occurred through 10,953. All 901 aligned reference samples matched
GAMEFRAME, VRAM, CGRAM and page pair in Corneria. The ordinary control
and experiment produced the same 226 ordered LCD hashes. Both processor
grant traces, the generated Super FX program, the ARM7 image and the
final intro audio counters matched the control. These are emulated
checks. There is no physical DS speed or audio waveform verification.

The flight took 29.068 s, or 7.74 picture changes/s versus the reference
15.03. The remaining 15.659 ms/tick is measured against the original
scene's cadence. The original game's opening check remains separate.
Ordered opening pictures matched, but only 359 of 408 GAMEFRAME
intervals aligned. The first and last LCD scans depend on boundary
sampling. With a one-scan shift the 410 opening images matched the
control in order.

### Checking for cartridge contention

With the same clocked host objects and Corneria reference, run
`sh tools/host/cart-bus.sh`. This builds private host objects and checks
all 6,010 tick reports before printing a CSV. The companion
`build/host/flight-bus-io.csv` lists the observed I/O offsets. The
probe wraps the generated call at `$7E:4F4C` and marks yields through
the port, so display handling while its call stack is suspended is
accounted separately. The regular DS image is unchanged.

In the 900-tick `clocklap` window, all 225 calls together contained
36,998 grants and 13,802,110 Super FX instructions. The grant count
agrees with the timed ARM9 call spans. While the CPU routine was active
the board interfaces saw no Super FX RAM reads or writes, register
reads or writes, direct DMA spans, ROM ownership tests or blocked ROM
reads. The active non-WRAM byte accesses through the general CPU
helpers consisted of 5,408 writes each to `$4202` and `$4203` and
5,408 reads of `$4217`. Those are the CPU multiplier inputs and high
result byte. The runtime already performs the multiplication directly.

During 74 suspensions, the probe counted 74 reads each of `$3030` and
`$3031` and 74 writes to `$303A`. The status and screen-mode accesses
belong to the suspended interval. The probe also counted 5,027,791
Super FX RAM byte reads outside the job with GO clear. That total is
specific to the host transfer path. Direct WRAM operations, inline
accesses and private GSU execution bypass the general CPU helper
counters. The board counters independently cover mapped chip calls.
This exercise does not measure DS memory latency or cache interference.

The two translated processors share one ARM9 instruction stream. The
6.096 ms/tick CPU interval is useful work and overhead interleaved with
rendering. There is no evidence here of the contact loop waiting for a
cart transfer. Separate the graphics job from the contact loop only
where memory ownership, guest timing and interrupt visibility permit.

### Measuring the math pass

Use `GSU_MATH=1` as in the [math trial](../../docs/CARTRIDGE.md#composable-math-trial)
debug command. This switch defaults to zero. The compiler
records overlapping candidates and selected sites in
`build/gsu/program.json` under `program.math`. Use a clocked build and run
both regular host checks first. Pass the same Super FX options to the
paired host probe, omitting the math switch, input ROM and output paths.

```sh
sh tools/host/math.sh --hook 01:a681 --experimental-region-layout \
  --experimental-edge-locals --experimental-page-clusters \
  --experimental-paired-branches --experimental-mask-loops
SF_SPLIT_CAP=1 sh tools/host/work.sh
SF_SPLIT_CAP=1 sh tools/host/work.sh '' '' flight
```

The paired probe reproduces the installed Super FX C byte for byte,
then compares both settings against the same host tick reports. It
checks the ordered scheduling logs and compares retired instruction
counts for every launch address, including grants ending inside a routine.
The last table attributes each executed combination to its launch address.
Only temporary host programs are built. The regular work reports and DS
cartridge stay in place.

The two single-instruction replays separately check the installed
program against its short-credit paths. Each `math` visit counts an
extended region, `dot` a combined three-product sum and `scale` a folded
byte extraction. These events add no guest instructions to the totals.
Count region and dispatch events separately. A larger region can
eliminate a link without eliminating a dispatch. For DS times use the
original timing windows and report any other changes to the image.

To isolate a change to signed byte arithmetic using archived runs,
check the CPU C and ARM7 hashes, the two matching host reports and the
ordered grant logs before comparing counters. These commands assume
the same clocked debug options, benchmark window and timed runner.

```sh
for suffix in '' -flight; do
    cmp "build/measure/clockmath$suffix-grants.log.gz" \
        "build/measure/clockbyte$suffix-grants.log.gz" || exit 1
    for build in clockmath clockbyte; do
        p="build/measure/$build$suffix"
        sh tools/cadence/gsu-opcodes.sh "$p" > "$p-opcodes.csv" || exit 1
    done
done
for suffix in -intro-work -work; do
    awk -F, -v signedOnly=1 -f tools/host/math.awk \
        "build/measure/clockmath$suffix.csv" "build/measure/clockbyte$suffix.csv"
done
```

The `signed` counter counts expressions when the generated consumer
executes. A nested extraction can contribute to both `scale` and
`signed`. A fall in `local` counts measures intermediate guest register
assignments removed in C. The ARM compiler may already remove them.
The [opcode report](gsu-opcodes.sh) uses the archived symbol map,
profile window, guest counters and site records to count executed ARM
instructions in generated Super FX pages inside the frame. It excludes
helpers outside those pages. `steps` includes conditional skips and
`executed` excludes them. The disassembler reads the profiled instruction
words, so neither comparison requires keeping a second cartridge.

### Measuring guarded loops

After the [clocked guarded build](../../docs/CARTRIDGE.md#guarded-memory-loops)
and both regular host checks, run the same comparison with only guarded
loops toggled. Keep the math flag on both sides.

```sh
SF_WORK_PASS=guarded sh tools/host/math.sh --hook 01:a681 --experimental-math \
  --experimental-region-layout --experimental-edge-locals \
  --experimental-page-clusters --experimental-paired-branches --experimental-mask-loops
SF_SPLIT_CAP=1 sh tools/host/work.sh
SF_SPLIT_CAP=1 sh tools/host/work.sh '' '' flight
sh tools/host/pager.sh 4 168 actual
```

The `guarded` counter counts entered iterations, including an iteration
that takes a conditional exit. The paired test checks guest reports and
the ordered grants. The separate single-step checks verify state and
memory at grant boundaries. The pager check uses this build's actual
peek pattern. An estimate with a different page size or eviction history
could predict different hits and different paths. For archived work
tables use `-v guardedOnly=1` in place of `-v signedOnly=1` above.

### Counting Super FX dispatches

Run `sh tools/host/work.sh` and `sh tools/host/work.sh '' '' flight` after
the host checks. The host-only [dispatch probe](../host/dispatch.h)
records `build/host/intro-edges.csv` and `build/host/flight-edges.csv`.
It excludes the copied board used for short-slice checks. Before
publishing each CSV the script compares the full replay log with its
host control. The [dispatch check](../host/dispatch.awk) verifies
dispatch and page counts for each launch and target PC against the
ordinary work table, including empty dispatches.

| Route | Event |
| --- | --- |
| `grant` | First page entry in a scheduled call, including a resumed launch |
| `cross` | New page entry after at least one unit of work in the same call |
| `restart` | Return to the local dispatcher in the current page function |

Add all three for total dispatches. Add `grant` and `cross` for total
page entries. A direct link between native regions bypasses the
dispatcher and contributes no row. `from` and `previous` describe the
last unit that retired guest instructions. The PC names the entry to
that unit, which can contain many instructions. At the start of a
grant the probe writes `000000,start`. `target` is the dispatch PC.
`next` names the first unit to retire instructions there or `empty`
if the grant ended without further work. `visits` counts dispatches.
`left_le_4` counts those with at most four guest instructions of credit
left. `first_instructions` sums instructions in the first unit only.

Recheck the saved host tables and rank all crossings by source and
target across launches with these commands.

```sh
LC_ALL=C awk -f tools/host/dispatch.awk build/host/work.csv build/host/intro-edges.csv
LC_ALL=C awk -f tools/host/dispatch.awk build/host/flight-work.csv build/host/flight-edges.csv
LC_ALL=C awk -F, '$6=="cross" {n[$2 " " $4]+=$7}
    END {for (k in n) print n[k], k}' build/host/flight-edges.csv | LC_ALL=C sort -rn | head
```

The [first region layout trial](../../docs/CARTRIDGE.md#region-layout-and-scanout-trial)
shows why the distinction matters. A reduction in total dispatches can
leave most page entries intact. The counts describe this workload and
never feed the placement algorithm. Compare the ARM9 profile and
display changes before drawing conclusions about speed.

### Checking shorter Super FX slices

Use the host work probe to compare different slice limits on exactly
the same guest work. These commands use the installed debug generation.

```sh
for cap in 370 1; do
    SF_SPLIT_CAP=$cap sh tools/host/work.sh
    SF_SPLIT_CAP=$cap sh tools/host/work.sh '' '' flight
done
```

For every scheduled call in the window, the host copies the incoming
Super FX device and cartridge RAM. It runs the original call normally,
then executes the copy with a maximum of `SF_SPLIT_CAP` instructions per
step up to the original deadline or STOP. It checks instruction counts,
all device fields including delayed fetch, flags, pixel queues, latched
IRQ and every RAM byte at that return. A mismatch fails at the first
affected grant. The private copy suppresses the external IRQ callback.
This relies on the host's immutable ROM reader and a side-effect-free
callback outside the copied state and RAM. Use the ordinary resident
host build. Do not combine it with a stateful observer or pager.

`build/host/*-split-CAP.csv` compares work counts and
`*-phase-work.csv` describes the original scheduler's phases.
One-instruction slices disable multi-instruction shortcuts. They still
use the same generated instructions and can share a bug. These are
host correctness and work-count checks. They do not measure DS speed,
authorize running beyond a deadline or test externally visible events
between the original grant boundaries.
