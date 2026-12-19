# Corneria host diagnostic

From the StarFoxDS root, use the generated code from the current
`make debug` or `make regen` run. Refresh the host objects whenever
the generated code, runtime, or port changes.

```sh
make -s -j6 -f tools/host/core.mk
sh tools/host/corneria.sh
```

The second command links a temporary host probe with the current objects.
It replaces only `build/host/corneria.log`. The standard host replay and
ARM images are unchanged. The default limit is 6,010 host ticks, or 4,470 with `CLOCKS=0`.
GPU3D checks the update sequence and page flips. Use the
[clocked software replay](../cadence/README.md#clocked-replay) to compare VRAM. An
optional first argument sets a different limit for investigation. A
short run still exits with an error if it misses the comparison window.

This route uses the [US Rev 2 reference](../cadence/README.md). The
original input holds Start for nine video ticks after ticks 300, 900,
1200, 1600, 2000, 2400, 3300 and 4000. The host reaches those screens
at different times. The replay waits for matching game counters, modes
and phases in order. During the final animated screen the counter stops
advancing. Reference ticks 3719 to 4000 span the last buffer swap
through the end of the map animation. The last pulse checks the buffer
pair, 41 swaps, 51 subsequent VRAM updates, their combined CRC change
and the palette. This is a replay cue only. Static differences can cancel
out of the combined CRC change. The diagnostic prints the full VRAM
checksum independently. A map mismatch leaves the transition unverified
even if gameplay passes. Each pulse supplies controller input only.

The target window is original ticks 6000 to 6900, starting at GAMEFRAME
402 and ending at 627. Both boundaries are phase `$06` in Mode 2. The
checker requires the corresponding VRAM, CGRAM and buffer pairs plus
225 game updates, 225 buffer flips and 225 picture changes. A trap, a
missing pulse or a different scene fails the diagnostic. Inspect the
first discrepancy before trusting later matches. Both the host and
interpreter checks require `build/reference-video/corneria.csv`.

To check coverage beyond the timed section while preserving the scored
log, run `SF_EXTENDED_LOG=1 sh tools/host/corneria.sh 9600`. Read
`build/host/corneria-extended.log` for the first later fault.

```sh
grep -E '^Corneria Start|^\[unresolved-|^SF error|^Signal/' build/host/corneria.log
```

A passing host run establishes scene coverage. Compare the same window
in the timed 4 MiB DS interpreter against the original 14.975 seconds
to assess speed. Host execution time has no bearing on that comparison.

## Training and campaign routes

The route above is the training route. Its fourth Start enters TRAINING
mode from the controls screen and its fifth leaves it with GAME selected.
It then reaches the map, the Corneria intro and the first level. It
remains the timing benchmark.

`sh tools/host/campaign.sh [ticks]` replays the campaign route
([campaign.h](campaign.h)) from power-on, 7,200 host ticks by default:

1. Start on the opening, then Start on the title.
2. On the controls screen: Start to show the TRAINING / GAME selector,
   Down to pick GAME, then Start.
3. Start on the mission map, then Start at the end of the Corneria intro.
4. After the launch cutscene, the first level: STAGE-1 and the wing's
   dialog. Then play: the ship steers left and right.

Each step waits for a display mode, phase byte and GAMEFRAME, so the
route also works when the schedule moves. The script writes
`build/host/campaign.log` and `build/host/campaign-keys.csv`. The latter
is the same input in the runner's `--guest-keys` format, for the build
that produced it.

`SF_CAMPAIGN_PLAY` selects the play: `steer` (default), `fire`, `both`,
`all` or `none`. `all` fires and steers in four directions, and holds A,
B, X, L and R in turn. After a game over the route goes once more
through the controls screen and the map. Pass enough ticks, for example
`SF_CAMPAIGN_PLAY=all sh tools/host/campaign.sh 60000`. The object
handlers that shots reach are listed statically, as described in
[Static callback coverage](../../docs/CARTRIDGE.md#static-callback-coverage).

`SF_CAMPAIGN_MODE=training` keeps TRAINING selected instead and starts the
play in the training level, about 1,150 host ticks in. It reproduces the
[Training crash](../../docs/CARTRIDGE.md#the-training-crash) of v0.1.0
within 1,000 ticks with any play.

Any host replay also accepts `SF_KEYS=file` in the same `--guest-keys`
format, and `SF_SHOTS=5000,5100` or `SF_SHOTS=every:100` with
`SF_SHOT_DIR` to save pictures as `tick-NNNNN.ppm`.

## CPU clock windows

To validate the conditional CPU path, build with
`make debug CLOCKS=1 CLOCK_LOOPS=1 CLOCK_WINDOWS=1`. Refresh the host
objects and Corneria log as above, then run the following from the game root.

```sh
sh tools/host/clock-windows.sh
```

The probe links the existing generated code with a temporary instrumented
adapter. From boot onward it checks each accepted charge against the full
timing estimator and a separate copy of the scheduler counters. It checks
PC history, the pending block, entry widths and the CPU and overlap clocks.
Both the instrumented run and a second run forcing all windows to decline
must reproduce every line of `build/host/corneria.log`. To skip only the
second run, set `SF_WINDOW_COMPARE=0`.

The summary covers the matched flight interval, excluding its first tick
and including its last. The table attributes attempts and opens to the
entry PC, internal edges and clocks to the departing PC, and closes to
the last pending PC. A blocked site includes conservative low-byte
collisions. A deadline refusal leaves the successor for the ordinary
scheduler. These counts show which paths ran. Use the timed interpreter
comparison below to evaluate speed.

## ROM cache sizes

After the host replay above, run these from the game root.

```sh
sh tools/host/pager.sh           # actual 8 KiB pages, 152 KiB of cache
sh tools/host/pager.sh 4 152     # verify the 4 KiB column
sh tools/host/pager.sh 4 168     # match the current CLOCKS=1 memory budget
sh tools/host/pager.sh 2 152     # verify the 2 KiB column
sh tools/host/pager.sh 16 152    # nine whole 16 KiB pages
```

Arguments select the physical page size in KiB (2, 4, 8 or 16) and total
cache budget in KiB. Each run links the existing generated CPU and GSU
objects against a private paged host runtime and the shared DS ROM pager.
Builds use two jobs under a temporary `build/host` directory. The script
prints results only after the replay matches every line of
`build/host/corneria.log` and the selected layout reproduces the predicted
miss count. It cleans up without replacing the reference log or cartridge.

The probe observes physical byte, word and copy requests from CPU, DMA,
HDMA and Super FX, including paired ROM latches. It records every page
crossed by a request. For each page size it maintains a list from most to
least recently used. A reference at zero-based rank `r` misses in every
cache of `r` slots or fewer. First references always miss. The lists warm
from boot and the counts cover the interval after the first matched flight
tick through the last. Speculative peeks could change the access sequence
between layouts, so any peek invalidates the comparison.

For the clocked 6,010-tick run (host log SHA-256
`252ff31933bea3a31961a469b8e0cee2bf5a8e711dfd3f0a167d0c415539ce15`),
all four host pager layouts matched the log byte for byte. The window
(4951, 5851] included 1,077,408 physical byte and 143,872 word requests,
zero bulk ROM copies and zero speculative peeks. A 152 KiB budget gives
the following results when rounded down to whole pages.

| Page size | Slots | Flight loads | Flight payload | Loads from boot through tick 6010 |
| ---: | ---: | ---: | ---: | ---: |
| 2 KiB | 76 | 21 | 42 KiB | 423 |
| 4 KiB | 38 | 35 | 140 KiB | 312 |
| 8 KiB | 19 | 2,408 | 19,264 KiB | 3,731 |
| 16 KiB | 9 | 3,278 | 52,448 KiB | 8,695 |

The host uses ordinary memory for cache slots. The 16 KiB test leaves
8 KiB unused and cannot use the 152 KiB fixed reservation directly.
A stock DS layout also needs space for the index, alignment, heap and
both processors. Check ARM9 page loads and elapsed time separately.

## Timed 4 MiB comparison

Use the stock interpreter with the local guest input, watch and top-screen
capture extensions. From the project root, use one build for the host
replays and timing run.

```sh
make debug
sh tools/host/check.sh
sh tools/host/corneria.sh
FRAMES=17000 sh tools/cadence/flight.sh
```

The flight script extracts eight Start presses from the host log and
samples the ARM9 at `RtlRunFrame`. It still requires the full software
VRAM and timing reference for a passing exit status. GPU3D draws outside
guest VRAM, so a completed run can report a time and fail this comparison.
Check the update count, buffer flips, palette, fault checks and interval
differences before using that time. See the [software replay](../cadence/README.md#clocked-replay)
for the separate reference comparison.
Set `PROFILE=1` to write a site profile to a fresh `build/measure/flight-pc`.
Use `FRAMES=25200` to extend the default 22,000 display refreshes. The
screenshot and final status dump in `build/debug/flight.*` can be later
than the measurement window. The runner also checks the final runtime
and Super FX fault words. A late failure invalidates that extended run.
The scorer checks the watch columns through the shorter of the host and
interpreter logs, keeping the timed end at the original landmark.
To require coverage beyond the initializer at tick 8,608 with the clocked
build, use the following after recording the extended host trace.

```sh
awk -f tools/cadence/reference.awk build/reference-video/corneria.csv build/host/corneria-extended.log && \
awk -v exact=1 -v requireThrough=8608 -f tools/cadence/flight.awk \
    build/host/corneria-extended.log build/measure/flight-guest.csv
```
For the clocked setup see [clocked replay](../cadence/README.md#clocked-replay).

The checks require matching input, counter, phase, buffer pair and
cumulative GSU instruction count through the last boundary. The screen
report requires 225 changes, 226 distinct top images and no black
scans. Partial frames still count as changed images. A printed time
on a **failed** reference check describes a workload only. The reference
still needs the same image sequence and interrupt cadence. The profiler and
display counters derive their boundaries from the host anchors. Update
any manually supplied host work counter arguments when those boundaries
change. The flight check requires the original reference CSV
and compares all 226 samples. If the reference and host window durations
agree, it also checks the game counter, video and palette memory and page
pair at each of the 901 ticks. It compares the host and reference picture
change or hold at each of the 900 intervals. Each renderer uses a different
pixel checksum so this cannot prove pixel equality.

The host work table records `local`, `rom_pair`, `read_pair` and `copy_pair`
visits separately. These events retire zero additional instructions.
`rom_pair` includes cases where the reader still needs two byte accesses.
`loop_tail` counts each accelerated iteration of a counted Super FX loop,
including iterations that enter partway through its body. Its instruction
count is zero because the constituent regions still account for the work.
`rom_stream` counts complete iterations using a contiguous ROM batch.
Compare their PCs with `program.rom_streams` in `build/gsu/program.json`.
A selected loop may still run through its original regions when the grant
is short or a transfer would cross a mirror.

Run `sh tools/host/work.sh` for the intro or the flight command above.
The diagnostic also writes `build/host/intro-grants.csv` or
`build/host/flight-grants.csv`. Each row groups actual Super FX step
calls by requested instruction budget. The wrapper checks the number
retired on every call. `first_scalar` counts a scalar start and
`last_scalar` counts a scalar that spent the final available instruction.
The last two columns count scalar and outer dispatch events with at most
four instructions left before the event. `dispatches` counts switch
entries including local restarts. `pages` counts the subset that has to
select a translation page. A direct link skips both. The wrapper only
links into the temporary host probe.

### Super FX requests and timing

For a clocked build, the same work command writes `intro-requests.csv`
or `flight-requests.csv` under `build/host`. It groups actual grants by
launch PC and checks the launch count and instruction total against
the independent work rows. A launch already active at the start or
unfinished at the end contributes its observed work, but only fully
observed launches count as complete. A single grant means one call
to the board. A synchronous launch can require multiple calls. A
cross-tick launch started and stopped on different guest ticks.

`before_poll` counts instructions before the first wait. `sync_poll`
and `deferred_poll` distinguish immediate waits from those after CPU
work. `after_poll` counts any other grants after the first wait.
`region` and `scalar` count instructions on those paths. The balance
includes already accelerated work such as fills, plots, accepted hooks
and mask loops. Each `mask` visit in the work CSV is a batch of complete
bit tests, with the instructions charged for the actual paths.
`intro-phases.csv` and `flight-phases.csv` give totals by scheduler
phase. These are host diagnostics. Instruction counts measure coverage,
and the timed ARM9 profiles measure the cost of executing it. A single
grant in a recording cannot prove the absence of observable side effects.

### Looking at waits outside the measured flight

Use a runner built with the optional `--profile-callers` extension.
Find the entry and retry instruction in the matching ELF before running.
For a selected example with the same eight Start pulses, run

```sh
arm-none-eabi-objdump -d --disassemble=Sync.isra.0 build/game/game.elf
# Replace these two example addresses after relinking.
PROFILE=1 FRAMES=23600 PROFILE_WINDOW=5541:5542 \
  PROFILE_CALLERS=020061c8:020061e6 sh tools/cadence/flight.sh
```

`PROFILE_WINDOW` changes which guest interval contributes to the ARM9
profile. The flight score still uses the original phase-six boundaries.
Ensure both requested boundaries were reached. The profiler needs a
fresh `build/measure/flight-pc` directory. In its `callers.csv` look up
`(entry_lr & ~1) - 1` in the ARM9 symbols. Compare completed calls with
entries before using the totals. Inclusive cycles include all the waits
inside the call. Adding the exclusive cache or BIOS costs a second time
would overstate the delay.
