# CPU accounting at GO and display interrupts

This is an isolated host experiment. No display hashes, frame numbers,
scene tests, guest addresses beyond the existing adapter's waits, or input
changes enter the timing policy. The probe leaves the DS image and project sources untouched.
It checks scheduling against Snes9x 1.63. No DS performance or hardware
timing is inferred from the host results.

## Reproduce

Build with `make debug PERFORMANCE=0` and run `sh tools/host/check.sh` first.
Use the same StarFoxDS host objects and US Rev 2 reference CSV as in
[the reference guide](../README.md). Run from StarFoxDS.

```sh
sh tools/cadence/irq/cpu.sh
SF_SKIP_DEBT=1 sh tools/cadence/irq/cpu.sh
SF_CHECK_HEIGHT=1 sh tools/cadence/irq/cpu.sh
```

The script compiles a private host adapter, reads the same eight Start
pulses, checks the 226 phase-06 samples with `reference.awk` and cleans up.
A mismatch returns status 1. The first two commands currently fail.
The third passes all 226 anchors and 901 aligned ticks. With equal spans
the checker requires GAMEFRAME, VRAM, CGRAM and buffer pairs at every tick.
Ordinary pixel addressing matches VRAM at 886 of the 901 ticks. As a negative
control, changing the VRAM checksum at probe tick 4952 leaves the anchors
intact and fails the aligned check at 900 of 901. The phase and Super FX
RAM counts remain diagnostic because the capture scanlines differ.
Set `SF_KEEP_DIAGNOSTIC=1` to
save the tick log and event rows under `build/host`. No builds outside
StarFoxDS are needed. `timing.py` reads two existing local source metadata
tables to generate a private descriptor table, with no ROM bytes saved.
Only this optional diagnostic requires Python 3 and the legacy sibling
checkout for its cycle table.

| Required metadata from the compiler submodule and legacy checkout | SHA-256 |
| --- | --- |
| snesrecomp-go/internal/cpu65816/decoder.go | f4cef3ba78eb92f2fd6ff863a6661559ccc9ea43342182cd169e3d437a2879e9 |
| ../snesrecomp/runner/src/snes/interp816.c | def4dd731128fc6a0441645cda7deacd5bd0f5611af0dd72301b8862c4e06b47 |

## Opening phase timing

Start with the [clocked replay](../README.md#clocked-replay), including
the host checks and the reference `boot.csv`. Pass the same Snes9x core
used to record that file.

```sh
CORE=/path/to/snes9x_libretro.dylib SF_DETAILS=1 sh tools/cadence/irq/phase.sh
```

The probe adds observers to a separate host executable. It replays the
reference, reads the serialized V and H counters and requires the same
reference CSV and 2,400 host reports. Each row aligns the previous first
phase 06 and looks two ticks back from the next first phase 06. This
is the last observation before phase 04. The low and high clocks bound
the block that published phase 02. A sample inside that block cannot
establish whether the store has executed. The IRQ callback uses line
`vTimer + 1`, while the sample offset starts at `vTimer`.

In the clocked opening all 407 updates reached 02 in the block at
`$02:D967` outside GO and IRQ. For the 359 equal-duration intervals,
the phase at the callback agreed on 296. Sampling at the estimated
reference raster position gave 352 matches. Two writes appeared early,
three late and two straddled the sample. This comparison explains part
of the difference between observations. It leaves 26 one-tick early
and 22 one-tick late intervals in the actual picture sequence. The
probe neither adjusts clocks nor scores DS speed.

## Check compiler clock estimates

From StarFoxDS, generate the optional report alongside the normal
cartridge and refresh the host objects before comparing them.

```sh
mkdir -p build/measure
SF_CLOCK_REPORT=build/measure/clocks.json make debug
sh tools/host/check.sh
SF_CLOCK_REPORT=build/measure/clocks.json SF_CHECK_HEIGHT=1 SF_CHECK_GRANTS=1 sh tools/cadence/irq/cpu.sh
```

At each checkpoint the probe follows consecutive rows in the same program
bank using the outgoing M/X width. It applies the direct-page, data bank
and branch adjustments, then checks both clocks and instruction count
against the live-byte decoder. Missing rows and differences fall back to
the decoder, so passing the video check alone says nothing about coverage.

The separate `clocks.txt` summary includes the first six misses and first
six differences. `uncertain` counts checkpoints touching any uncertain row,
even if they match. `unique_rows` counts all report entries, `used_rows`
counts distinct rows visited, and `chained` counts checkpoints requiring
a continuation lookup. Both runs must agree when grant profiling is on.
Set `SF_KEEP_DIAGNOSTIC=1` to keep the summary alongside the unchanged logs.

A requested clock check fails on any missing or different estimate
after the reference comparison. Omit `SF_CLOCK_REPORT` for the
original decoder-only experiment.

### Static timing results

The first report covered 9,504,975 of 9,516,025 measurements. All
11,050 misses were resolved by considering alternate M/X inputs with
identical instruction boundaries and repricing each operation. An
immediate operand whose width changes stops this inference. The report
created no additional executable variants. All generated CPU source and
header files compared byte for byte with the existing output.

The new report contains 25,494 primary and 17,188 alternate estimates.
During the 6,010-tick host run, 4,484 rows were visited 9,979,609 times.
All 9,516,025 clock estimates and the corresponding 36,668,801 guest
instructions agreed with the live-byte probe. No lookup fell back.
There were 390,367 measurements spanning multiple rows and 11,657
touching an uncertain row. The checker uses the same entry D and DB
approximation as the live decoder. Agreement tests the translation of
this model. It cannot establish the original hardware's timing.

Counting actual spans separately from the direction of the final
branch, 3,937 distinct PC and width pairs started a measurement. Of
those, 34 had more than one observed sequential endpoint. These 34
accounted for 306,245 visits. A single constant per address and width
would lose that distinction. An observed single endpoint elsewhere
does not prove a single endpoint on every possible path.

With the two later object roots and the indexed field discovery in bank
08, the report now has 43,004 rows. The probe used 4,485 rows in
9,979,611 visits, with 390,369 chained lookups. All 36,668,801 operations
still matched with zero estimation misses or differences. The later
`$0A:8790` object entry increases the report to 43,006 rows. All
9,516,025 measurements and the 36,668,801 operations in the same
6,010-tick window still match. The diagnostic flags 11,657 estimates
as uncertain even though they agree with its decoder.

Neither the JSON nor the host lookup table goes in the cartridge.
The [clocked replay](../README.md#clocked-replay) uses the separate C
header emitted by the same compiler. It fails on any missing charge.
For a timing-aware generator, carry charges on the executed control
edges, including IRQ entry and exit. Preserve partial credit at device
handoffs. The limits below still apply.

## Results

Compare the original ticks 6000–6900 with probe ticks 4951–5851, both
from GAMEFRAME 402 through 627 at phase 06. The 225 intervals comprise
10 three-tick, 205 four-tick and 10 five-tick updates in the same order.
The optional height check affects pixel addresses only.

| Host configuration | Ticks | Exact VRAM / 226 | Exact intervals / 225 |
| --- | ---: | ---: | ---: |
| Previous 64-instruction limit | 898 | 222 | 221 |
| Complete blocks, no overrun carry (`SF_SKIP_DEBT=1`) | 897 | 200 | 216 |
| Complete blocks, ordinary pixel addressing | 900 | 222 | 225 |
| Complete blocks with `SF_CHECK_HEIGHT=1` | 900 | 226 | 225 |

The [saved comparisons](cpu-samples.csv) use ordinary pixel addressing.
The map CRC at Start 8 is `00c51e0c`. Final VRAM is `402364f2`. Buffer pairs,
palettes and the guest's IRQ-derived lag (`$14E3`) matched at all 226
anchors. VRAM differed at 452, 453, 463 and 464. The extra lag check uses
the reference WRAM byte at the end of each corresponding `retro_run` and
field 10 of the probe event log. The ordinary reference CSV does not
include that byte.

### Host grant comparison

Run the opt-in comparison after refreshing the host objects with the
same generated program.

```sh
SF_CHECK_HEIGHT=1 SF_CHECK_GRANTS=1 sh tools/cadence/irq/cpu.sh
```

This runs the same diagnostic twice. The second executable counts work
through the same host-only wrapper used by `tools/host/work.sh`, with
the board compiled from the same source as the first run. It determines
the measurement window from the first run's flight anchors, then checks
the complete tick and IRQ logs byte for byte before printing counts.
The 6,010-tick comparison passed. The separate reference checks
still apply. To save `grants.csv`, `work.csv` and `blocks.csv` alongside
the uninstrumented logs, also set `SF_KEEP_DIAGNOSTIC=1`. Otherwise the
script removes its temporary directory.

Both columns used generated GSU C with SHA-256
`f488780b66788204e372d98c1a0f21abea2972cf6a034b32b9c39288811953d0`
and the same 225 flight updates. The port column comes from its ordinary
host build, measured with
`sh tools/host/work.sh 3794 4469 flight`.

| Work in GAMEFRAME 402–627 | Port scheduler | IRQ and height diagnostic |
| --- | ---: | ---: |
| Host ticks | 675 | 900 |
| CPU checkpoints | 875,362 | 879,481 |
| Checkpoints with GO set | 375,174 | 381,114 |
| Calls to `sr_gsu_step` | 375,174 | 42,798 |
| Distinct requested budgets | 2 | 117 |
| Page selections | 602,017 | 268,920 |
| Switch entries including page selections | 2,247,668 | 742,131 |
| Scalar instructions | 1,287,574 | 207,482 |
| Total retired GSU instructions | 51,408,785 | 50,810,625 |

The ordinary port requests 32 instructions at each nonpolling checkpoint
with GO set. The diagnostic waits until there is new scanline credit,
then issues that credit together. Of the 42,798 calls, 36,938 requested
370 instructions and 4,766 requested 16,384. No call returned zero.
The diagnostic reduced scalar work by 83.9% and switch entries by 67.0%.
The changed schedule also changed game state and the amount of guest
work. These counts compare two different workloads at matched progression.
They give no DS speed estimate. The runtime decoder in the diagnostic
and extra video ticks have costs of their own. The budgets in this
table are observations only.

### Why the last four intervals changed

The old estimate stopped after 64 instructions in a packed CPU block
starting at `$03:BB4C`. The last charged instruction was at `$03:BBD2`.
The block actually runs through an RTL at `$03:BCE4` for a total of
181 instructions. One execution per update meant the probe missed 117
instructions and an estimated 2,988 master clocks on every update.
This was the only truncated block observed in the window.

For example, in GAMEFRAME 531 the estimated renderer launch moved from
clock 97,912 to 101,128 including refresh and HDMA. That moves the grant
from line 71 to line 74 of the current period. The earlier probe gave the
renderer 1,110 extra issues before the IRQ. The host set phase 02 just
before that interrupt and reached frame 532 one tick early. Full-block
accounting fixed this and the three other intervals entering 582–584.
It also fixed all four lag disagreements at 520, 532, 565 and 589.
No per-game clock correction or input changes were made.

The corrected probe observes approximately 4,065 CPU block entries and
18,199 estimated CPU instructions per flight update. DMA charges 177,432
clocks per update on average. Three active HDMA channels account for an
estimated 16,076 clocks per video period. The largest period overrun was
75,498 clocks. These are measurements, never thresholds.

## What is charged and what still needs proof

* [Snes9x FX code](https://raw.githubusercontent.com/snes9xgit/snes9x/1.63/fxemu.cpp)
  uses an emulator-specific issue estimate. For this NTSC configuration
  that is 370 instructions per line at CLSR=0 and 925 at CLSR=1. A launch
  can use the current line immediately unless it was consumed already.
  [The scanline scheduler](https://raw.githubusercontent.com/snes9xgit/snes9x/1.63/cpuexec.cpp)
  handles remaining line grants. These values are **not hardware data**.
  The probe assumes 262 lines of 1364 master clocks and stable raster timing.
* M/X-sensitive opcode lengths and basic cycle counts are read at actual
  checkpoint PCs, including RAM-resident code. WRAM and slow ROM accesses
  use 8 clocks, internal cycles and estimated MMIO accesses 6. The probe
  adds direct-page, width, index and taken-branch penalties where known.
  The 58-clock IRQ entry estimate needs validation. Nested checkpoint
  callbacks are intentionally suppressed by the runtime, so IRQ blocks
  use the existing read-only SR_EVENT_EXECUTION_BLOCK stream instead.
* This host reader knows the test board's 1 MiB LoROM mirror and WRAM.
  It does not resolve all effective addresses. Unknown page crossings,
  self-modification, PLP/XCE, branch grouping and promoted or resumable
  blocks can all affect the estimate. Decoding stops at a control transfer,
  the next observed block, an invalid fetch or the program bank boundary.
  Each valid 1–4 byte instruction reduces a finite byte budget. Keep this
  runtime decoder confined to the diagnostic.
* [DMA timing](https://raw.githubusercontent.com/snes9xgit/snes9x/1.63/dma.cpp)
  charges 8 clocks per GDMA byte and channel while GO is clear. It omits
  GDMA startup and concurrently active stalls. The HDMA estimate walks
  current descriptors before raster dispatch. Each active line uses 18
  sync clocks plus 8 per active channel and byte, with 16 for indirect
  pointer reloads. Refresh uses 40 per line. The inverse CPU-to-master
  mapping groups steals at the middle of a line, neglecting exact H phase,
  short lines, irregular HDMA endings, register changes and timer moves.
* This **partial scheduler** still allows the existing synchronous poll
  to overrun. A partial excess from a period with GSU activity and a
  vertical timer is carried once as CPU time. A gap of a whole period
  or more is discarded. CPU-only checks are enabled only after GSU work
  in that interval. Unconditionally yielding in CPU-only intervals stalled
  the map transition at frame 104. Those guards limit the experiment.
  They are not general scheduling rules.
* Allowing the synchronous poll to suspend exposed SCMR $29 with GO
  still set. The reference's fx_checkStartAddress can admit low program
  banks under RAN alone. Our sr_gsu_step requires RON. A separate probe
  of the reference's permissive behavior missed the seventh Start, whose
  nine-tick pulse no longer reached the same latch. It was removed.
  Never force grants, shift controller pulses or compensate by scene.
  Model the IRQ, temporary bus loss and resume time before proceeding.

## Separate video and scheduling checks

The diagnostic sets `SNESRECOMP_GSU_CLIP_PLOT_HEIGHT` on a temporary
copy of the host pixel routines. The optional cartridge build sets the
same switch through `CLIP_HEIGHT`.
It suppresses PLOT and span writes outside the configured background height,
retains the R1 increment and leaves object addressing unchanged. The change
isolates a difference between pixel address wrapping and clipping.
With the height check, the GAMEFRAME counter, VRAM CRC, palette and page
pair matched at all 901 tick boundaries, including intermediate ticks.
Ordinary addressing matched 886/901 VRAM CRCs. Full VRAM CRCs cannot
establish output pixel or audio parity on hardware.

The raw tick logs differ at **22/901 intermediate phase and ready flags**.
Each discrepancy has the host at phase 00 with ready 1 and the reference
at phase 02 with ready 0. The two recorders sample at different points.
The host logs after its display callback. For all 22 discrepancies the
reference's serialized V counter was 225 with a vertical timer of 207,
about 24,552 master clocks later. An isolated observer of the first host
transition into phase 02 placed all 22 between 3,964 and 22,666 estimated
clocks after the callback. That is consistent with sampling skew. Check
the two systems at matched scanline positions before changing grants.

The full GSU RAM CRC differed at 550/901 ticks. The reference can return
midway through an interrupt or with GO active. For example, at reference
tick 6194 the CPU has reached `$7E3B92` with SFR `$0020`. The host completed
that synchronous launch before the IRQ. The phase-06 gate does not prove
equivalent device timing.

CPU block callbacks run before a block executes. Three earlier trials
delayed charging unexecuted continuations at a yield, counted CPU-side IRQ
and DMA time during GO, or did both. All three retained the 222/226 result.
Concurrent charging alone cannot model a transfer with revoked bus grants.
In the original trace 26 of the 226 samples have GO set while SCMR has
neither grant. A 10,752-byte DMA can span that interval inside a single
packed CPU run. Charge CPU time while the device is stalled, including
mid-run bus changes, before advancing to the next issue opportunity.

## Compiler implementation plan

1. The opt-in compiler report now estimates time from DecodeKey and
   each decoded guest instruction. Preserve the charge through lowering
   as a side effect of each IR path even when host operations disappear.
   Fold known widths, memory classes, DP low byte and branch costs.
   Emit adjustments only for actual unresolved effective addresses,
   taken edges, page crossings and block-move lengths.
2. Sum straight runs between externally visible boundaries. Add an
   immediate to one local guest-time accumulator at run exit, with one
   deadline compare. Flush before GO, DMA, controller reads, bus grant
   changes, interrupt masks and returns. Keep exact residual cycles.
   Run a long loop in chunks capped by the next event. For a deadline
   inside a block, split at a safe instruction and retain a resume point.
   A repeated poll can advance to the next event only with proved effects.
3. Attach a charge to the actual entry in `emitBlockStatements` or
   `sr_compact_run_enter_block`. Keep the packed cursor and acceptance
   guards. Avoid billing the same instructions at a native continuation.
   Use the original block span. A single compiled body can cross report
   rows. Retire the previous pending charge before scheduling and install
   the incoming charge only after an entry-side yield returns. The host
   probe can currently bill a pending head early across a raster yield.
   Save and restore pending state around IRQs, including IRQ execution
   while the ordinary callback is suppressed.
4. Preserve the current refusal of promoted execution while checkpoints
   are active. If adding timing there later, charge accepted blocks after
   guards and handle resumes explicitly. `writer.position` can repeat or
   omit a lead. Its notifications cannot establish what ran.
5. Compare static charges to an independently stepped CPU, then match
   IRQ order, DMA overlap, all 226 snapshots, motion and audio. Preserve
   the no-input intro and measure actual cost separately in the stock
   4 MiB interpreter build. Neither exact parity nor DS speed is proven.

The first 12 fields are tick, line, GAMEFRAME, phase, GSU instructions
retired, DMA clocks while GO is low, yields, launches, CLSR, $14E3,
$1200 and SFR. Fields 13–27
give serial CPU clocks, concurrent CPU clocks, serial blocks, serial IRQ
handler clocks, cumulative observed blocks, estimated instructions and
unresolved reads, serial GSU cost in CPU-available clocks, active HDMA
mask, H timer and enable, estimated time without an ongoing GO, full-period
HDMA estimate, missed HDMA fetches and cumulative carried clocks. The
event is before the raster IRQ. The tick log is afterwards.
