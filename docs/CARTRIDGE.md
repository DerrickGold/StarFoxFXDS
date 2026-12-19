# Star Fox cartridge and timing notes

The US revision 2 program launches code on a Super FX graphics support unit
(GSU). The most useful overlap with Pilotwings is in **cartridge access,
scheduling and data movement**. A DSP-1 command has a known input and output
protocol. The GSU runs game-supplied code that shares memory with the CPU.
One launch path explicitly does CPU work before checking for completion.

This is the cartridge inventory for the experimental port. Addresses and counts below come from the local
cartridge. Timing observations are from the [SNES reference run](../tools/cadence/).
The [ARM9 checks](../tools/reference/) exercise isolated GSU launches.
No full-game DS speed is established.

The historical commands in these notes predate the
[gameplay defaults](../BUILDING.md#gameplay-defaults). When reproducing a
measurement, add `PERFORMANCE=0` to Make and keep the explicitly listed flags.

## Identify the input

| Field | Observed value |
|---|---|
| Image | `sf.sfc`, 1,048,576 bytes, no copier header |
| SHA-256 | `82e39dfbb3e4fe5c28044e80878392070c618b298dd5a267e5ea53c8f72cc548` |
| CRC32 | `8fc4e6d0` |
| Header at file offset `$007FC0` | `STAR FOX`, map `$20` (LoROM), cartridge type `$13` |
| ROM size, save RAM, region, revision bytes | `$0A`, `$00`, `$01`, `$02` |
| Checksum | `$F930` matches the low 16 bits of the byte sum, complement `$06CF` |

The save RAM field alone cannot size the device's working memory. The
startup loop at `$1F:BE81` clears `$70:0000–7FFF` in eight-byte groups.
The two VRAM transfers below reach the last byte of that 32 KiB window.
Test other mirrors and ownership separately before generalizing the map.

## Trace the CPU handoff

All banked addresses below are guest addresses. For the high halves of
the ROM banks listed here, the file offset is
`bank * 0x8000 + (address & 0x7FFF)`. Preserve the *execution* PC when
decoding a routine copied to work RAM (WRAM). Its local calls and indexed
jumps use the destination bank.

Reset at `$00:FF9C` branches to `$00:FF96`, enters native mode and jumps to
`$1F:BDB1`. Initialization calls `$1F:BE41`, then `$1F:FDFB`. Two
descending, inclusive byte loops install the following regions.

| ROM source | Execution location | Purpose |
|---|---|---|
| `$1F:FE1E–FE7E` | `$00:0101–0161` | Interrupt code including the IRQ entry at `$00:010C` |
| `$02:8000–D9C1` | `$7E:3193–8B54` | CPU routines, tables, IRQ dispatch and GSU launch wrappers |

**Common launch** at `$7E:4EE9` (source `$02:9D56`) takes an 8-bit bank in A
and a 16-bit start PC in X. It writes A to `$3034`, selects bank zero for
data, writes `[$1260] | $18` to `$303A`, then stores X at `$301E–301F` (R15).
The high byte completes the launch. The loop at `$7E:4EFD` reads the low
status byte at `$3030`, masks `$20` and repeats while set. The wrapper writes
`[$1260]` back to `$303A`, restores the data bank and returns.

Searching the image for `A9 bb A2 ll hh 22 E9 4E 7E` gives **63 static
call sites** in CPU banks `$02` and `$03`. Every literal long call to this
wrapper has that adjacent pair of immediate loads. Bank `$01` has 58 sites
and 30 distinct PCs. Bank `$06` has five sites and five distinct PCs.
These are candidate GSU roots. Reachability, call frequency and indirect
GSU targets require separate checks.

| CPU site | GSU entry | Observable contract |
|---|---|---|
| `$02:E225` | `$01:D68B` | Passes a word from `$1FC9` through `$70:0028` and reads the word back after completion. Native with `GPU3D=1` ([wipe.h](../port/wipe.h)) |
| `$02:E2B2` | `$01:B301` | Startup initializes shared arguments, then copies `$2000` bytes from `$70:1000` to `$7F:0000` in words after completion |
| `$02:DA65`, `$02:F11F`, `$1F:DE78` | `$01:AC1D` | Three additional calls to the second wrapper, described below |

**Overlapping launch** at `$7E:4F10` (source `$02:9D7D`) writes two
words to `$70:2B22` and `$70:1A2A`. It starts `$01:AC1D` at `$7E:4F32`,
calls `$7E:4F4C` for CPU-side work, then polls at `$7E:4F3A`. Preserve
that interval, the ordering of shared-memory accesses, and possible IRQs.
The 35 constant targets above plus this entry give 36 initial roots for
a separate GSU decoder. Do not decode their contents as 65816 routines.

## Count completed pictures

In this path `$02:F2B0` sets the V/H timer pair to 207/0 and `$02:F2EC`
writes `$31` to `$4200`. The IRQ stub reads **16 bits** at `$3030` and
returns early if bit 15 is set. The other branch calls `$7E:3193` and
increments `$1200`. The dispatcher uses the direct-page byte `$00` as a
byte offset into the word table at `$7E:3198`. The 16-bit IRQ read and the
8-bit busy poll must retain their distinct register effects.

The update at `$02:D956` saves and clears `$1200`, waits for phase zero,
clears `$1F10` and selects phase two. The IRQ advances the transfer in stages.

| Phase | WRAM handler | Work |
|---|---|---|
| `$02` | `$7E:3AFD` | Select phase `$04`. DMA `$70:2C00–55FF` to the VRAM word address in `$4A`. Set `$18BB=1`. |
| `$04` | `$7E:3B46` | Select `$06` or `$18` based on `$1F0D`. DMA `$70:5600–7FFF` to `[$4A]+$1500`. Set `$18BB=2` and update `$3038`. |
| `$06` | `$7E:3BAA` | Defer while `$1F10` is zero. When ready, update the display, write `$210B`, swap `$4A/$4C` and clear `$00`. |
| `$18` | `$7E:38DF` | Alternate display path with its own register and OAM updates, buffer swap and phase clear. |

Both DMA jobs use channel 0, mode 1, alternating `$2118/$2119` writes.
Each job transfers `$2A00` **bytes** (10,752). The second destination
advances by `$1500` **words**. The handlers clear bit 3 relative to the
`$1260` shadow in `$303A` before each transfer and set it afterward.
Keep the two jobs distinct even if the memory ranges are contiguous.
The CPU waits for `$18BB=2` at `$02:DA4C`, clears it and reaches the
overlapping launch at `$02:DA65`. Sampling once per video tick can miss
the intermediate value of 2.

From tick 6,000 to 6,900 in Corneria, Snes9x 1.63 at 100% Super FX speed
recorded **225 counter increments, 225 buffer flips and 225 changed RGB565
pictures over 900 video ticks**. At 60.0988 guest ticks per second, this
averages **15.02 pictures per second**. Of 224 intervals, 204 lasted four
ticks, ten lasted three and ten lasted five. The active-play counter at
`$7E:15BB` advanced from 402 to 627. Other scenes can reset it or leave it
unchanged. The 454 VRAM changes in this window include partial updates.

Measure guest video ticks per emulated DS second and the spacing of
completed pictures at matching inputs and scene boundaries. Compare the
sequence of buffer flips, counter deltas and picture changes to the
[reference tool](../tools/cadence/). Report each scene separately. Keep
tracking guest audio and input on ticks that repeat a picture. A target
of 60 distinct 3D pictures per second would misclassify this scene.

## What to share with Pilotwings

The US revision 0 Pilotwings loop at `$00:CAD7` tests DSP-1 status at
`$3F:C000`, reads four words from `$3F:8000`, and scatters them to two
WRAM tables for 176 rows after command `$0A`. The protocol differs from
the GSU handoff. The following work can live in the shared toolchain.

1. **Describe cartridge accesses in the IR.** Track bank, address, width,
   order, side effects and ownership across calls. A proven DSP-1 stream
   can use a bulk device operation. A proven GSU launch can bind a compiled
   guest entry and schedule it. Keep each processor's state and math rules
   separate. Share arithmetic only after proving the same signedness,
   precision, rounding, overflow and visible flags.
2. **Bound waits by the next observable event.** Advance only to the first
   device transition, interrupt or other guest deadline. Preserve the last
   read, flags, elapsed cycles, and observer callbacks. Fall back to ordered
   accesses when read effects, timing or the intervening CPU work are unknown.
3. **Resolve spans consistently.** Ask the cartridge for a contiguous
   readable span and its lifetime before any CPU copy, DMA or HDMA shortcut.
   End grants at ownership changes or map boundaries. Retain ordered byte
   transfers for MMIO, active observers and unsupported transfers. Keep
   hardware-specific buffering and memory placement in the platform layer.

## A reusable fixed-point multiply

Three CPU call sites at `$02:FC1B`, `$03:B969` and `$03:DD0D` select the GSU
entry `$01:823E`. In the local image the straight-line region ends at
`$01:8293` with STOP. It loads three input words and nine coefficients,
then writes three results. Each output combines three products. The
nine FMULT instructions at offsets `824C 8253 825B 8265 826C 8274 827E
8285 828D` feed ROL. The first term of each group selects register 5 with
TO before rotating. Confirm the source register, pending prefixes and
carry chain before combining these operations in an IR pass.

For the signed 16 × 16 product P, FMULT produces the high half and puts
bit 15 in carry. The rotate folds that bit back into the low end. Thus
the value is `(uint16_t)((uint32_t)P >> 15)`, the same as the high half
of `sr_upd77c25_product` and the value returned by `sr_dsp1_mul`.
[The ares GSU implementation](https://github.com/ares-emulator/ares/blob/master/ares/component/processor/gsu/instructions.cpp)
provides a reference for FMULT, TO, ROL and ADD.

Truncate each product before adding terms. Shifting after accumulation
can carry discarded fractions into a result. The extreme product
−32768 × −32768 wraps to `$8000`. Preserve the rotate's carry from
product bit 31, the sign and zero flags, intermediate registers where
live, and the GSU's own execution time, shared-memory writes and STOP.
A backend could reuse a signed product and bit extraction in the IR,
while each chip supplies its own side effects. The GSU launch still
needs a board implementation.

Run the [arithmetic check](../tools/q15.c) from StarFoxDS with a local
snesrecomp-go checkout beside it.

```sh
mkdir -p build
cc -std=c11 -O2 -Wall -Wextra -Werror -Isnesrecomp-go/runtime/include tools/q15.c -o build/q15
build/q15
```

This checks all 131,072 combinations of product bits 15 through 31 and
851,968 signed operand pairs against the existing DSP helper. No ROM is
required for this check. It proves the shared value calculation only.
The three launch sites are static candidates. This gives no evidence
of their execution frequency or share of Star Fox frame time.

## Implementation status

The [reference verifier](../tools/reference/) now checks the startup unpack,
the word round trip, both matrix signs and the overlapping launch at its
observable boundaries. The independent Snes9x samples matched the generated
host and ARM9 code for seven launches with two scheduling budgets each.
The opt-in shared board now handles CPU register routing and ownership
checks. The portable bus tests compare both 10,752-byte transfers with
scalar reads, using a synthetic board.

The [game adapter](../port/game.c) now runs the generated startup and
relocated CPU routines. A CPU checkpoint advances the GSU by up to 32
instructions during overlapping work or 16,384 at either known GO wait.
It handles a pending GSU IRQ separately from the scanout timer. The IRQ
stub and phase handlers are guest code. The two startup IPL transfers
can batch confirmed bytes on the ARM7. The helper leaves boundary bytes,
bank transitions and control writes to the generated CPU code.

The stock 4 MiB debug build uses the primary 256 KiB ROM cache. Returning
the optional secondary cache to the heap was necessary as the generated
object handlers grew. A larger executable can link successfully and still
leave too little heap for the PPU and audio at startup.

The [host check](../tools/host/check.sh) matches the first visible frame,
the lettering, the formation, the planet flyover, the transition to the title
and the full title. On the no-input route these occurred at host ticks 48,
118, 226, 842, 1320 and 1444. The corresponding Snes9x ticks are 197,
292, 400, 1250, 2076 and 2200. These are guest-state landmarks. Cooperative
waits and the lack of instruction-cycle accounting change the pacing.

### Stock DS result

See [pixel spans and arithmetic](#pixel-spans-and-arithmetic) for the
current default. The first table records the earlier drawing experiments.
Its last column was the control for the first compiler comparison.

All three measurements used the no-input opening, compact O1, fit, ARM7
audio and the stock 4 MiB timed melonDS interpreter. The scalar control
comes from the saved pre-optimization run. Each column uses the same
guest landmarks. An interval starts on the first DS refresh with
`g_sf.ticks` at least the starting tick and ends at the first refresh
reaching the ending tick. This excludes boot and the title sound upload
from the drawing comparison.

| Measurement | Scalar control | Compiled spans | Spans and CPU polygons (previous default) |
| --- | ---: | ---: | ---: |
| ARM9 text and constants, bytes | 2,588,840 | 2,589,400 | 2,591,080 |
| ARM9 BSS, bytes | 510,720 | 510,736 | 510,720 |
| First visible checkpoint, refresh at tick 48 | 2,039 | 2,039 | 2,028 |
| Opening, refreshes from tick 48 to 1,276 | 23,225 | 21,482 | 18,527 |
| Opening, emulated ms per guest tick | 316.13 | 292.41 | 252.18 |
| Opening, instruction fetches (millions) | 8,087 | 7,192 | 6,319 |
| Opening, instruction cache misses (millions) | 149.93 | 157.81 | 125.07 |
| Flyover, refreshes from tick 842 to 1,276 | 10,505 | 9,396 | 7,433 |
| Flyover, emulated ms per guest tick | 404.59 | 361.88 | 286.28 |
| Sound upload, refreshes from tick 1,277 to 1,278 | 2,401 | 2,508 | 2,406 |
| Full title, refresh at tick 1,444 | 29,124 | 27,437 | 24,190 |

ARM9 initialized data was 568 bytes throughout. The ELF sizes exclude the
heap and the reserved ROM, audio and stack areas. Spans saved 7.5% of the
opening time. The additional polygon replacement saved 13.8% relative to
spans. Together they saved **20.2%** overall in the opening and **29.2%**
in the flyover. Opening throughput rose from 3.16 to 3.97 guest ticks per
emulated second. Each finished 3D picture takes several ticks. This remains
far below real time. The runner's host FPS measures how fast the emulator
ran on the computer.

The previous default reached tick 1,758 after 26,600 refreshes, with 1,750
timer IRQs, 6,626 completed GSU launches and no CPU dispatch errors or
GSU faults. The DS showed the animated title. The checks below cover
guest state on the host. DS screenshot checks are visual only.

| Debug cartridge before native regions | SHA-256 |
| --- | --- |
| Scalar control | `8affd9cf391214367d3dab3c623b80eea7b74d095fac348ae929c99ff5fad2dc` |
| `make debug POLYGONS=0` | `a15581b066ac16c973978d93bc87c698d6d1a1d3738d1cca263da17e3d64d51c` |
| `make debug` | `ca26596b5ee0e450ea6b349e59f63af56e1c1ce4a276494a782b626844adb0da` |

With the ARM toolchain on PATH, run this after either Make command from
the project root. This replaces the previous timing output. Both builds
should run past tick 1,444 by 28,400 refreshes.

```sh
addr=$(arm-none-eabi-nm build/game/game.elf | awk '$3=="g_sf" {print $1}')
test -n "$addr" && (
  cd build/debug || exit 1
  ../../../melonDS-bigram/build-core/melonds-stock StarFoxDS.nds \
    --ram 0 --no-jit --arm9-cache timed --fast --headless --frames 28400 \
    --cache-csv drawing.csv --cache-counter "0x$addr" \
    --shot drawing.png --dump "0x$addr:64:drawing.bin" &&
  awk -f ../../tools/intro.awk drawing.csv
)
```

A separate ARM9 profile of the previous default used `RtlRunFrame` as its
entry and `--profile-window 900:930`. All 30 calls returned. Grouping
`sites.csv` modeled cycles by symbol gave 30.8% in GSU helpers
(`fx_*` excluding opcode wrappers and the span shortcut), 27.1% in
`fx_op_*`, 20.5% in `page_*` and 3.4% in the generated `run` dispatcher.
The polygon walker, slopes, span and pixel functions together occupied
about 5.2%. These are exclusive costs by executing PC. The generated
functions include real guest work as well as dispatch and bookkeeping.
Their combined cost is not a prediction of achievable savings.

### Super FX instruction and dispatch results

The no-input replay used the same US revision 2 ROM, compact CPU O1, fit,
ARM7 audio, 256 KiB primary ROM cache and existing flat polygon hook in
every row. The runner was `melonds-stock --ram 0 --no-jit --arm9-cache timed`
on the 4 MiB configuration. The rows are cumulative compiler stages.
The final row is the baseline for the next comparison.

| Stage | Opening refreshes | Opening ms/tick | Flyover ms/tick | ARM9 text and constants (bytes) | Title at refresh |
| --- | ---: | ---: | ---: | ---: | ---: |
| Previous default with CPU polygons | 18,527 | 252.18 | 286.28 | 2,591,080 | 24,190 |
| Batch complete word-fill iterations | 15,835 | 215.54 | 249.46 | 2,590,944 | 20,969 |
| Compile multi-instruction regions and factor scalar dispatch | 9,715 | 132.24 | 153.86 | 2,051,360 | 14,422 |
| Split at loop targets and link local successors | 5,245 | 71.39 | 86.46 | 2,063,248 | 9,628 |
| Group four pages, compile bank changes and indirect loads, retain Q15 fusion inside regions | 4,776 | **65.01** | **78.41** | 2,088,296 | 9,055 |

Opening ticks 48 to 1,276 took **74.2% less time**, or **3.88×** the
previous throughput. Flyover ticks 842 to 1,276 took **72.6% less time**.
The resulting 15.38 and 12.75 guest video ticks per emulated second are
still below the SNES video clock. A completed picture can take several
ticks. The Corneria reference above measures a different scene and unit.

| Opening ARM9 counters (millions) | Previous default | Linked regions |
| --- | ---: | ---: |
| Instruction fetches | 6,319.01 | 1,646.82 |
| Instruction cache misses | 125.07 | 18.08 |
| Data reads | 2,184.66 | 524.18 |
| Data writes | 1,485.61 | 292.03 |

Counters sum the per-refresh CSV rows after the first tick 48 sample
through the first tick 1,276 sample. The GSU object shrank from 845,175 to
342,389 bytes. Linked ARM9 text and constants fell by 502,784 bytes.
Final data and BSS were 568 and 510,720 bytes. The final step spent about
25 KiB more than the previous step and saved another 8.9% of opening time.

**Static coverage.** The compiler covered 14,921 of 15,229 decoded
instructions in 1,952 regions with 1,210 delayed exits and 2,046 direct
links. It also found 14 word fills, 12 pixel loops and 159 Q15 sites.
The emitter retained a scalar entry at every decoded PC. No scene or
cartridge addresses were added to the shared compiler.

**Observed execution.** A separate host run counted 105,158,200 guest
instructions between the same two ticks. The sum below matches the
instruction counter delta. The 8,035,244 native block visits included
7,028,195 direct jumps (87.5%). These counters were absent from the DS
timing builds.

| Path | Retired guest instructions |
| --- | ---: |
| Compiled regions, including 858,304 Q15 sequences | 62,793,894 |
| Existing polygon hook | 22,427,930 |
| Word fills | 17,351,104 |
| Pixel spans | 1,570,354 |
| Individual instructions | 977,836 |
| Standalone Q15 sequences | 37,082 |

The separate ARM9 profile over calls 900 to 930 fell from 646,919,834
to 158,774,251 modeled cycles. The generated dispatcher occupied 2.52%
of the final profile and individual opcode wrappers 1.46%. Pixel commit
(7.00%), span plotting (4.83%) and the two 16-bit sum helpers (6.04%
combined) now warrant investigation. Costs are exclusive by executing PC.

**Checks.** This historical `make debug` run used the interpreter command
above with `--frames 10800`. It reached tick 2,316 with 8,486
completed launches, zero CPU dispatch failures and zero GSU faults.
Tick 48 arrived at refresh 1,675. The title audio upload from tick 1,277
to 1,278 still took 2,279 refreshes outside the measured opening.
The no-input and Start host logs matched the original scalar logs at
every tick (1,444 and 650 respectively). The six independent visible
checkpoints, span and polygon checks and 14 isolated ARM9 cases passed.
This covers the opening and title in emulation. Flight and physical DS
performance still need separate checks.

- Debug NDS SHA-256 `83722d11295e5cb9ac273b9728249e826397877ff9846909e813009beacaa514`
- Generated GSU C SHA-256 `7b995da3cc2130335115f19f9a81b733b342d47a37447c2a0cb7b46b72cf2820`
- Timing CSV SHA-256 `8d3a99a7da2bf62a6113135faad2b4ff5831dc1d89e0556da2c2812c5b899e67`

### Pixel spans and arithmetic

The same US revision 2 opening ran without input in the timed stock 4 MiB
melonDS interpreter with JIT off. Every stage used the default `make debug`
settings, including compact CPU O1, fit, ARM7 audio and the existing flat
polygon hook. Only the shared GSU compiler and runtime changed. The first
row reuses the preceding capture. Each subsequent row adds to the last.

| Stage | Opening refreshes | Opening ms/tick | Flyover ms/tick | ARM9 text and constants (bytes) | Title at refresh |
| --- | ---: | ---: | ---: | ---: | ---: |
| Linked regions | 4,776 | 65.01 | 78.41 | 2,088,296 | 9,055 |
| Four-plane writes and span batching | 4,582 | 62.37 | 73.60 | 2,088,672 | 8,827 |
| Arithmetic flag analysis after folding | 4,476 | 60.93 | 72.18 | 2,084,832 | 8,759 |
| Equal-byte word fills and cheaper final span edges | 4,360 | **59.35** | **70.06** | 2,084,928 | 8,616 |

The opening (ticks 48 to 1,276) took **8.7% less time**. The flyover
(ticks 842 to 1,276) took **10.7% less time**. Throughput reached
16.85 and 14.27 guest video ticks per emulated second respectively.
A finished picture may take several guest ticks. This remains below
real time. The separate title sound upload took 2,313 refreshes, up
from 2,279. Each stage was measured once.

| Opening ARM9 counters (millions) | Linked regions | Current |
| --- | ---: | ---: |
| Instruction fetches | 1,646.82 | 1,473.90 |
| Instruction cache misses | 18.080 | 18.109 |
| Reads | 524.18 | 460.32 |
| Writes | 292.03 | 258.87 |
| Write misses | 21.66 | 15.66 |

Instruction fetches dropped 10.5% with essentially unchanged
instruction-cache misses. The GSU object fell from 342,389 to 338,611
bytes. Final ARM9 data and BSS were 568 and 510,728 bytes.

**What ran.** The generated C has 560 full sum helper calls, down from
1,451. A further 356 sites compute carry or carry and overflow. Of 151
in-region Q15 sites, 115 skip flag calculation. The host census counted
721,961 executions of this Q15 shortcut out of 858,304. Every word fill
executed during the sampled opening used zero. The optimization applies
to any repeated byte with enough remaining instructions, including fills
that wrap inside the selected RAM bank.

The separate ARM9 profile of calls 900 to 930 returned all 30 calls.
Modeled cycles fell from 158.77 to 139.26 million. Time in named pixel,
span, plane write and plot helpers fell from 26.81 to 17.24 million
cycles. Named sum, flag, shift and product helpers fell from 16.17 to
11.47 million. These are exclusive symbol totals. Inlined work counts
toward its caller, so the full replay is the performance comparison.

**Repeat the measurement.** Run `make debug` and the [interpreter command](#stock-ds-result)
above with `--frames 9800`. The final run reached tick 2,142 after 7,906
completed launches with zero CPU or GSU faults. Both host logs matched
the original scalar run for every tick, including the separate Start
route. All six independent visible checkpoints, 14 isolated ARM9 runs
and the span and polygon comparisons passed. No physical DS or flight
performance has been established.

- Debug NDS SHA-256 `42057d27e9e4a8efe775a64f93a34bbb2b14314eb627ceb4af981b5e37eaa10d`
- Generated GSU C SHA-256 `c4115965c0207302b783317ff69f412740c702dece9047c1506afe89c8bce253`
- Timing CSV SHA-256 `93e542a690f0ee5dfb25dd529884ba7fef610318d7bb2b9479338403f11f5a7c`

### Scheduling and guest work

Measured the same no-input opening in the timed stock 4 MiB melonDS
interpreter. Each build used `make debug`, compact `-O1`, fit, ARM7 audio
and the existing CPU polygon hook. No new game replacements were added.
The control is the saved pixel spans and arithmetic build. The second row
combines two changes, so its elapsed delta cannot be credited to either
change alone. The last row adds only the wider region plan.

| Build | Opening ms/tick | Flyover ms/tick | Checkpoints ms/tick | Generated GSU ms/tick | ARM9 text and constants |
| --- | ---: | ---: | ---: | ---: | ---: |
| Control | 59.341 | 70.043 | 4.377 | 21.273 | 2,084,928 B |
| Filter idle checks, omit auxiliary history and batch division | 56.952 | 68.231 | 2.572 | 20.954 | 2,085,464 B |
| Extend GSU regions from 16 to 32 instructions | 56.218 | 66.816 | 2.591 | 20.117 | 2,069,304 B |

Opening and flyover use elapsed ARM9 timestamps at `RtlRunFrame`
boundaries 48 to 1,276 and 842 to 1,276 respectively. All 1,228 calls
returned. Each build was measured once. Whole display refresh counts
for the opening were 4,360, 4,184 and 4,131. This coarser method gives
56.23 ms/tick in the final run. The two cost columns are exclusive
modeled ARM9 times by linked function, with inlined code charged to
its caller. The checkpoint column includes the block callback, game
scheduler and any separate IPL guard. The GSU column includes helpers
in the generated object. Pixel, device, polygon and cartridge functions
are separate.

**Scheduling.** Keep full block callbacks. The port disables auxiliary
history with `SNESRECOMP_BLOCK_TRACE_AUX=0`, preserving the PC ring and
live observer records. The adapter filters the existing wait and startup
sites by low byte before testing the full address. CPU status, GO slices,
fault detection and IRQ servicing remain independent of that filter.
All three opening profiles recorded 1,020,439 block entries, 976,627
checkpoint entries, 87,825 calls to `sr_gsu_step` and 1,846,522 ROM
latches. The first transfer phase fell from 53.06 to 48.20 ms per tick.

**Generated code.** Three restoring division loops qualified. In the
final host replay 24,809 batches covered 3,072,093 guest instructions.
The wider plan reduced ordinary compiled region visits from 7,247,078
to 6,176,887 compared with the second row. Short slices and interior
entries still use individual instructions. Outer dispatch attempts rose
from 2,143,554 to 2,249,988, and instruction cache misses rose from
17.89 to 18.71 million. Treat the small additional time improvement as
provisional. The final GSU object was 322,751 bytes. ARM9 data and BSS
were 568 and 510,352 bytes.

**Where to look next.** The host work report attributed 92,369,859 of
105,158,200 instructions to 409 launches at `$01:AC1D`. This includes
the work already handled by hooks. To rank the remaining regions, the
table pairs ordinary compiled guest work with the modeled cost of ARM9
instructions mapped directly to cases in the generated page functions.
The line-number object was built with `-g1` and checked for identical
disassembly and relocations. These estimates cover instructions mapped
to the listed cases, excluding out-of-line helpers and shared dispatch.
Optimizing compilers can merge tails and move source locations.

| Guest region heads, inclusive | Likely operation | Compiled guest instructions | Direct ARM9 ms/tick |
| --- | --- | ---: | ---: |
| `$01:8A6B–8AE8` | Load point coordinates, fixed-point projection and clip tests | 6,532,194 | 0.440 |
| `$01:8DE4–8E37` | Index a record, copy two words and merge flags | 3,417,214 | 0.303 |
| `$01:91B4–9257` | Signed determinant tests | 4,227,475 | 0.284 |
| `$01:A907–A95A` | Rounded fixed-point dot products | 3,484,995 | 0.230 |

Across the entire opening, the shared GSU word and byte load and store
helpers alone cost 2.92 ms/tick. A useful follow-up is to combine
fixed-stride RAM accesses while preserving odd word lanes, wrapping,
overlap, final transfer address and scheduling exits. The report is
diagnostic only. The compiler has no dependency on this ROM, the guest
PCs or the capture.

**Verification.** The host intro and Start-skip reports matched the
saved scalar reports for all 1,444 and 650 ticks. The six independent
visible checkpoints, polygon and span comparisons and 14 isolated
ARM9 tests passed. The host recorded 408 picture checksum changes in
the measured interval. At the measured DS tick rate that corresponds
to about 5.9 picture changes per second. This is an estimate for this
intro only. The full title arrived at refresh 8,411 versus 8,616 in
the control. The title upload alone took 2,391 versus 2,313 refreshes
outside the opening window. No physical DS or playable flight was tested.

**Reproduction.** Run the [stock interpreter command](#stock-ds-result)
with `--frames 9300`. For the timestamp profile, read the address of
`RtlRunFrame` from the matching `build/game/game.elf` and add
`--guest-frame-pc 0xADDRESS --guest-csv guest.csv --arm9-profile opening-pc --profile-window 48:1276`
using a fresh output directory. On the host run `sh tools/host/check.sh`
and `sh tools/host/work.sh` to reproduce the guest counts separately.

- Debug NDS SHA-256 `134bdfe7f4a7a9aaf245168e888ab3ed19ec91d1e6ec0ac93237be8037093b02`
- Generated GSU C SHA-256 `60194b765897e6e41350d22863b966b88e5e18d1d1e3b75c68724b856c4cc25f`
- Timing CSV SHA-256 `2ba9a9aed70dd2180b951fa7031015b51edcbfec74f7d3187e1883f65fd6f505`

### Shared memory, display and upload changes

These are successive stock 4 MiB timed melonDS interpreter runs with
the same no-input US Rev 2 cartridge, compact CPU O1, fit, ARM7 audio
and the pre-existing polygon replacement enabled. Each row is one run.
The first two timing columns use the earlier diagnostic windows (48 to
1276 and 842 to 1276) measured at ARM9 entry timestamps. The last two
use [matching game states](../tools/cadence/README.md) rather than fixed
display durations.

| Build | Opening ms/tick | Flyover ms/tick | ARM9 text + constants | Matched opening | Matched flyover |
| --- | ---: | ---: | ---: | ---: | ---: |
| Wide regions control | 56.218 | 66.816 | 2,069,304 | 43.59% | 43.35% |
| Grouped RAM and DMA to WRAM | 54.084 | 64.513 | 2,075,704 | 45.34% | 44.97% |
| Reuse unchanged scanout state | 52.959 | 63.289 | 2,075,880 | 46.34% | 45.91% |
| CPU discovery, compare waits, IPL stream and PPU changes | 52.240 | 62.482 | 2,115,340 | 46.98% | 46.51% |
| Separate scroll and window counters, Super FX in ARM O2 | 47.632 | 57.540 | 2,519,860 | 51.59% | 50.63% |
| Aligned cartridge RAM, more callbacks, ARM Os program, ARM O2 device | 48.001 | 57.422 | 2,375,236 | 51.17% | 50.71% |

For the speed percentage divide the original emulated seconds by DS
emulated seconds. The opening covers DS ticks 48 to 1272 and Snes9x
ticks 197 to 1958. Its 408 picture changes take 29.302 seconds in the
reference and 57.264 seconds in the aligned run (13.92 and 7.12 changes
per second). The flyover covers DS ticks 840 to 1272 and reference
ticks 1246 to 1958. Their respective budgets are 23.939 and 27.424 ms
per DS game tick. Use the actual scene when making this comparison.
The host trace supplies the state and picture checks. The linked DS
program supplies the tick counter and elapsed time. This comparison
does not verify DS pixels or physical hardware timing.

- The compiler grouped 1,542 static memory operations into 392 groups.
  The control work trace visits 5,435,915 grouped operations in 1,533,213
  groups. Shared bank selection and dead address-latch elimination preserve
  the order of each data access. The separate DMA shortcut handles a
  672-byte cartridge-to-WRAM transfer via $2180.
- Suppressing redundant HDMA captures reduced calls from 235,212 to
  73,983. Separate effective scroll and window generations then reduced
  CaptureLine from 0.776 to 0.244 modeled ms/tick. The earlier source
  buffer was odd-addressed, so the word path could never run. After
  aligning it, ppu_dmaVramFast fell from 1.430 to 0.538 modeled ms/tick.
- The title sound upload, outside both windows, fell from 2,246 to 550
  display refreshes in the stream test. Packet payload words rose from
  55,045 to 78,013. All handshakes still run on the ARM7. These counters
  cannot establish listening quality.
- The ARM Os program object was 401,739 bytes versus 731,275 bytes
  with ARM O2. Keep the smaller version to allow more reachable CPU
  functions in the 4 MiB image. Several changes landed together, so the
  total time differences cannot isolate compiler flags from layout effects.
- All six checks and all 1,444 opening and 650 Start-skip host ticks
  matched the earlier scalar logs. Load the matching debug ELF symbols
  when reproducing the [interpreter profile](#scheduling-and-guest-work).
  Score it with `awk -f tools/cadence/score.awk build/host/intro.log guest.csv`.

Aligned run debug NDS SHA-256
`d2002937dd3c8bf67b6a95105ff0709bc0e65aa867c70aab58c0187c7aa829be`.
Its generated GSU C SHA-256 was
`e01c2ad36830e65f8fd8123b2e4b4bbbb01ad0843df701f5b0a7092cf90610c4`.
This row precedes blanking IRQ support and the subsequent gameplay work.

### Linked regions and flight diagnostics

All rows below use `make debug`, the existing polygon hook, ARM7 audio,
the stock 4 MiB interpreter with JIT disabled and timed ARM9 caches.
The opening window advances from GAMEFRAME 13 to 421. Timing is from
guest boundaries. Snes9x takes 29.302 seconds over the same progression.
Scene progression alone cannot verify a displayed image.

| Successive build | Opening seconds | Opening pace | Flyover pace | ARM9 text bytes |
| --- | ---: | ---: | ---: | ---: |
| Aligned baseline | 57.264 | 51.17% | 50.71% | 2,375,236 |
| Shared ITCM helpers, VBlank IRQs and added CPU coverage | 54.724 | 53.54% | 53.09% | 2,449,452 |
| Indexed Super FX dispatch and script targets | 53.783 | 54.48% | 54.40% | 2,534,696 |
| Linked loop tails, selector joins, packed CPU runs and added callbacks | 52.997 | 55.29% | 55.27% | 2,211,232 |
| Short grants with independently planned regions | 52.516 | 55.80% | 55.17% | 2,413,952 |
| Partial fill, ARM packed executor and staged tile updates | 51.390 | 57.02% | 55.84% | 2,581,828 |
| ARM dispatch with Thumb helpers and the next initializer | 51.558 | 56.83% | 55.62% | 2,464,684 |
| Guarded flag forwarding, ROM helper and another object callback | 49.769 | 58.87% | 58.46% | 2,519,576 |
| Native relocated loops and the next object callback | 49.921 | 58.70% | 58.32% | 2,545,212 |
| Alternate Super FX entries and word-fill tails | 49.435 | 59.27% | 58.56% | 2,548,620 |

The extended callback inventory exceeded the stock link limit with
unpacked CPU runs. Packing 65C816 instructions recovered enough space
to keep native Super FX code. The last two builds have different CPU
layout and generated code. Only the separate host work counts isolate
the change in Super FX instruction handling. The driver still uses all
execution checkpoints. The compiler uses no game addresses or profiles
to choose its optimizations.

| Work window | Build | Single instructions | Outer dispatches | Guest instructions |
| --- | --- | ---: | ---: | ---: |
| Intro 48–1276 | Indexed | 1,075,446 | 2,249,988 | 105,158,200 |
| Intro | Linked | 578,008 | 1,584,148 | 105,158,200 |
| Intro | Short grants | 331,711 | 1,346,821 | 105,158,200 |
| Intro | Short grants plus partial fill | 271,919 | 1,287,029 | 105,158,200 |
| Intro | Alternate entries | 232,773 | 1,208,788 | 105,158,200 |
| Flight 3794–4469 | Indexed | 4,369,444 | 5,410,085 | 51,408,785 |
| Flight | Linked | 3,997,580 | 4,985,366 | 51,408,785 |
| Flight | Short grants | 1,627,461 | 2,780,384 | 51,408,785 |
| Flight | Short grants plus partial fill | 1,476,036 | 2,628,959 | 51,408,785 |
| Flight | Alternate entries | 1,287,574 | 2,399,093 | 51,408,785 |

**Corneria** uses [eight Start pulses](../tools/host/CORNERIA.md). In
the original, ticks 6000 through 6900 contain 225 updates in 14.975
seconds, or 15.02 updates/s. The indexed build took 50.446 seconds on
the DS emulator. Linking took 50.530 seconds, short grants took 44.028
and the staged tile build took 43.225 (5.21 updates/s, 34.64% pace).
These are provisional workload comparisons. All four runs match the host's
phase, GAMEFRAME, buffer pair and cumulative Super FX retirements at
every boundary through 4469. The host reaches the correct initial VRAM
and palette but ends with VRAM CRC `5cc0ca04` instead of `402364f2`.
Only 5 of 226 phase-six VRAM checks match the original. A host probe
with hooks disabled and one instruction per issue gave the same states.
The original controller latch and display IRQ can advance during a long
GO poll. The current driver can run through that interval before the
next scanout. Do not tune the inputs to hide the discrepancy.

In the linked flight profile the ARM9 cost model attributed 36.51 ms
per port tick to generated Super FX code, 12.29 to CPU code, 5.29 to
video and 4.24 to checkpoint handling. Within the Super FX total,
translated pages took 14.87, single instruction helpers 6.61 and outer
dispatch 4.33. The extra delay in flight is a reason to measure both
scenes even after the opening reaches its target.

The staged tile build used 3,092,760 bytes for ARM9 text, data and BSS.
Its debug image SHA-256 was
`cca5b63d639709170a7be637f288b5e91b9c0ef796e19f63ca474517e5c8d82f`.
In flight the ARM9 model attributed 26.14 ms/tick to generated Super FX
code, 13.96 to CPU code, 5.13 to video and 4.20 to checkpoints. Its last
measured flight boundary was 4469. An unrecognized call at tick 4798
led to adding the initializer in directory entry $64. The compiler
discovers its installed handler. Later flight still needs coverage.

The shared renderer can prepare inactive tile data in spare background
VRAM and change the character base in VBlank. Here are top-screen RGB
changes between refreshes before and after staging.

| Scene | Game updates | Before | After | Previously stable hashes retained |
| --- | ---: | ---: | ---: | ---: |
| Opening | 408 | 829 | 409 | 408/408 |
| Flyover | 144 | 284 | 144 | 144/144 |
| Title | 41 | 82 | 41 | 41/41 |
| Flight | 225 | 393 | 225 | 225/225 |

Stable means visible for at least two refreshes in the earlier build.
One extra change remains during opening. This compares two DS builds.
Comparing the original independently, all 226 palette and page samples
agree, but only 10 of 225 update intervals do. The first interval differs
at GAMEFRAME 403 and the first VRAM mismatch follows at 404. A host-only
experiment charging DMA time and bounding the GSU grant across the
asynchronous poll improved VRAM matches to 175/226. It still advances
225 updates in 830 ticks versus 900. No new grant model is enabled.
No physical DS timing or audio fidelity has been established.

### Native relocated loops and alternate entries

Keeping every relocated block native linked at 3,141,880 ARM9 bytes,
but boot stalled at ROM setup before the SNES state was allocated.
Selecting only cycles in the relocated control-flow graph retained
1,072 native instruction addresses and recovered 85,728 bytes. The
loop selection uses the decoded graph. The measurements below do not
feed it. A separate 500-refresh boot test now checks actual guest progress.

| Successive build | Opening seconds | Early flight seconds | Provisional flight pace |
| --- | ---: | ---: | ---: |
| Guarded flag forwarding and ROM helper | 49.769 | 41.788 | 35.84% |
| Native relocated loops | 49.921 | 41.353 | 36.21% |
| Alternate Super FX entries | 49.435 | 40.400 | 37.07% |

The last build added 15 short overlapping regions (62 guest instructions).
An explicit target in a delay slot gets its own ordinary entry. Its parent
still executes the slot with the delayed target. A word-fill candidate
can also be a store in a larger loop. The original bulk helper and the
restart point after a partial store remain intact. The measured change
from the preceding build was 0.486 s in the opening and 0.953 s in
flight. Single runs include layout effects. Both builds agreed on the
ordered top-screen RGB hashes after collapsing repeated refreshes in
each window (410 opening, 145 flyover, 42 title and 225 flight).

The alternate-entry stock run took 20.231 s for the flyover, 2.758 s for the title
and 63.554 s from opening through title, including the sound upload.
The first opening boundary was at display frame 1553. The timings
exclude that initial wait. Flight had 225 updates and 225 flips, or 5.57
updates/s with no black scans. The ARM9 profiler attributed the following
costs per tick in milliseconds. These are exclusive estimates from the
timed interpreter. Elapsed time comes from the guest boundary clock.

| Window | Generated GSU | CPU | Video | Checkpoints | Pixel ops | GSU device | Polygon | Cart | Other | Model | Elapsed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Opening 48–1276 | 13.83 | 8.06 | 5.57 | 2.35 | 3.24 | 1.55 | 1.22 | 1.02 | 1.90 | 38.73 | 41.56 |
| Flight 3794–4469 | 24.30 | 12.58 | 5.13 | 4.25 | 2.70 | 2.37 | 1.36 | 1.20 | 2.81 | 56.68 | 59.85 |

The flight GSU total includes 12.23 ms in translated pages, 2.79 ms in
single-op handlers and 2.30 ms in outer dispatch. In the opening these
translated pages account for 7.79 of the 13.83 ms attributed to generated
GSU code. The three most expensive translated pages in flight (0062,
0063 and 0069 in this ELF) account for 6.18 ms together. The first two
are also the two largest in the opening. The two most frequently retired
instruction sequences by work in flight load indexed data, update pointer
registers and copy words or perform multiply-adds. Grouping has already
removed redundant bank selection. Word helpers, register publication and
individual ROM latch calls remain. These are candidates for static data
flow analysis. Instruction counts alone do not give their exclusive time.
The page numbers are for interpreting the profile only.

Flight needs 22.18 ms
per tick at the *current* 675-tick schedule. Matching the reference's
900 ticks would change that budget and redistribute the work. Measure
elapsed time over the same guest progression after any scheduling change.

The ARM9 image has 2,548,620 bytes of text and constants, 572 bytes of
data and 510,352 bytes of BSS. The linker range from `0x022e24fc` to
`0x0233e000` gives an upper bound of 375,556 bytes for the heap before
allocations. The debug NDS SHA-256 is
`08b6758952f677a4780cf2bd93884b0749d5bd6d2f355b7e751188a11d5764dd`.
The logged stock run reached boundary 4946 without a reported CPU or GSU
fault. Extending the host run reached a missing transfer at tick 5106
from `$1F:D32F` to `$06:FAAC` in M1X0. The follow-up below covers that transfer.

### Register forwarding and paired transfers

These are successive builds with the same `make debug` settings, JIT
off, timed ARM9 cache, stock 4 MiB melonDS, ARM7 audio and the existing
flat polygon hook. No new game replacement was used. The opening is the
no-input US Rev 2 run over DS ticks 48–1272 (408 updates in 29.302 s in
the reference). The [Corneria route](../tools/host/CORNERIA.md) covers
DS ticks 3794–4469 (225 updates in 14.975 s in the reference). The flight
times are for comparing the workload only. The DS schedule still fails
the original reference check.

| Cumulative change | Opening s | Opening pace | Flight s | Flight pace | ARM9 text bytes |
| --- | ---: | ---: | ---: | ---: | ---: |
| Alternate entries (`slots`) | 49.435 | 59.27% | 40.400 | 37.07% | 2,548,620 |
| Register forwarding, ROM pairs and bank 09 callbacks (`locals`) | 48.716 | 60.15% | 39.916 | 37.52% | 2,546,348 |
| RAM pairs and bank 0A callbacks (`pairs`) | 49.134 | 59.64% | 40.332 | 37.13% | 2,561,188 |
| Direct pair helpers and shared ITCM placement (`leaf`) | 48.666 | 60.21% | 40.132 | 37.32% | 2,561,196 |

Each row is one run. Callback coverage and placement changed alongside
the generated operations. The final build saved 0.769 s in the opening
and 0.268 s in flight relative to `slots`. The earlier `locals` build ran
flight 0.216 s faster but still faulted after that window. There is no
isolated speedup established for pairing RAM accesses. In flight the
final version averaged 25,240 instruction misses per tick, up from
24,563. Data reads missed 8,187 times per tick, down from 8,622. Data
writes missed 9,889 times, down from 10,020. These are emulator estimates.

The compiler forwards register values only when the same path overwrites
them before a join or observer. It pairs contiguous ROM latch reads and
word loads with a proven stride. Ordered copies still store the first
word before reading the second, even if the addresses overlap. The shared
ITCM list can place the transfer helpers on the ARM9. Disassembly showed
that the two RAM pair helpers no longer called individual word helpers.

| Generator report | Static sites including slices | Intro visits 48–1276 | Flight visits 3794–4469 |
| --- | ---: | ---: | ---: |
| Local register definitions | 3,379 | 10,168,631 | 4,680,965 |
| ROM pair paths | 92 | 179,511 | 97,045 |
| RAM read pairs | 98 | 382,504 | 106,480 |
| Ordered RAM copy pairs | 4 | 110,378 | 58,178 |

The report includes the four copies in its 102 word pairs. Slices may
overlap. Visits count guest operations, with byte fallback possible for
ROM pairs. The totals remain 105,158,200 and 51,408,785 guest instructions.
These counts cannot tell how many ARM instructions the C compiler saved.

**Where ARM9 time goes.** The same exclusive estimates as above give
the following milliseconds per tick for `leaf`. The wider intro profile
includes four ticks after the scored opening. The model omits some
elapsed time, including waits. The elapsed column uses the boundary clock.

| Window | Generated GSU | CPU | Video | Checkpoints | Pixel ops | GSU device | Polygon | Cart | Other | Model | Elapsed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Intro 48–1276 | 13.20 | 8.09 | 5.55 | 2.29 | 3.23 | 1.55 | 1.28 | 1.03 | 1.89 | 38.10 | 40.92 |
| Flight 3794–4469 | 24.10 | 12.61 | 5.11 | 4.08 | 2.69 | 2.36 | 1.41 | 1.19 | 2.78 | 56.32 | 59.46 |

Generated Super FX code remains the largest category in both windows.
Its 24.10 ms in flight includes 12.23 ms in translated pages, 2.81 ms
in single-instruction handlers and 2.24 ms in outer dispatch. The flight
counter recorded 375,174 CPU checkpoints with GO set and 2,399,093
dispatches. Those are distinct events. A host-only wrapper counted
actual calls to `sr_gsu_step` by the requested instruction budget.
The per-site work CSV and guest tick log were byte-identical to the
corresponding captures without the wrapper in both windows.

| Window | Budget | Calls | Filled budget | Instructions | Dispatches | Scalar instructions |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Intro | 32 | 77,257 | 77,257 | 2,472,224 | 255,068 | 95,550 |
| Intro | 16,384 | 10,568 | 5,694 | 102,685,976 | 953,720 | 137,223 |
| Flight | 32 | 369,385 | 369,385 | 11,820,320 | 2,006,637 | 1,238,283 |
| Flight | 16,384 | 5,789 | 1,962 | 39,588,465 | 392,456 | 49,291 |

The short flight grants contain 23.0% of instructions, 83.6% of outer
dispatches and 96.2% of scalar execution. A scalar instruction starts
178,245 of those grants. Of the 1,238,283 scalar instructions, 502,464
execute with at most four instructions left. This identifies a place to
test resumable compiled regions while preserving the exact grant limit.
The two grant sizes also run different mixes of code. Counts alone cannot
establish that grant length causes the whole difference, or translate
it into saved milliseconds. Preserve the ordering of GO writes, DMA and
IRQs when changing any CPU work estimates.

The flyover took 20.014 s, title 2.759 s and opening through title
62.737 s including the sound upload. The opening started at display
refresh 1546. After collapsing repeated refreshes the ordered screen
hashes matched `slots` in all four windows (410 opening, 145 flyover,
42 title and 225 flight). Flight had no black scans, 225 flips and
5.61 updates/s. This compares two DS builds, so the original timing
and picture checks remain separate.

The ARM9 image contains 572 bytes of data and 510,352 bytes of BSS
in addition to text, for 3,072,120 bytes total. ITCM ends at
`0x01ff7680` (30,336 bytes used). The linker range `0x022e53dc` to
`0x0233e000` leaves at most 363,556 bytes for heap before allocations.
The debug NDS SHA-256 is
`a758b73e0a48f6eaafaae4c27a7afdbf99d07d16b02f156266342fb5a03c31bb`.

**Coverage.** The compiler now recognizes an initializer that shares a
bank between two long callback fields. Enabling the field analysis for
banks 09 and 0A found the two targets at tick 5106, `$06:FAAC` and
`$0A:8304`. This raised CPU variants from 5,787 to 5,860. There are
still 75 unresolved indirect sites and 338 stub markers. The extended
host run reached 9,600 ticks. The 22,400-refresh ARM9 run matched host
phase, GAMEFRAME, buffer pair and cumulative GSU retirement at every
boundary through tick 5541 with no reported CPU or GSU fault.
A second run of the same image with 26,400 refreshes checked those
same fields through tick 6866. The isolated ARM9 GSU test passed all
14 checks. The host intro, Start and flight traces through tick 4469
matched the saved port traces.

**Separate transition stall.** For the extended run we kept the input
and timing options from `tools/cadence/flight.sh`, increased `--frames`
to 26400 and set the interpreter's `--profile-window 5541:5542`.
Tick 5541 began at refresh 21679. The next tick began at refresh 22664,
a delay of 985 refreshes (16.47 emulated seconds). Exclusive ARM9 costs
included 6.08 s in `apu7_link.o`'s `Sync`, 3.15 s in
`CP15_FlushDCacheRange` and 0.26 s in generated Super FX code. Another
4.44 s was outside the ELF symbol mapping, primarily at addresses
beginning with `0xffff`. The guest resumed. Investigate transfer batching
and acknowledgment waits separately from steady flight. This stall
falls outside all the scored windows above.

**Reference differences.** The port still advances through this flight
in 675 ticks versus 900 on the original-speed Snes9x reference. Its
host run matches 5/226 VRAM samples, 10/225 intervals, all palettes
and all buffer pairs at the phase-six anchors. The [host IRQ experiment](../tools/cadence/irq/README.md)
removed a 64-instruction accounting limit and now matches all 225
intervals over 900 ticks. With normal pixel addressing it matches
222/226 anchor VRAM checks and 886/901 aligned VRAM checks. Adding
the diagnostic height check matches all 901 GAMEFRAME, VRAM, CGRAM
and page-pair observations. Phase still differs on 22 ticks and
Super FX RAM on 550. The probes sample at different raster positions.
Neither experiment changes DS scheduling. Audio, physical timing and
complete processor equivalence remain unverified.

### Page dispatch and resuming word fills

The next two compiler builds used the same stock 4 MiB interpreter,
ARM7 image, guest settings and input windows as `leaf`. A compiled
Super FX page now keeps control when the PC remains in its 1 KiB range.
It checks progress, budget, bank, faults and GO at re-entry. A fill
resuming at the first increment can finish that iteration and continue
at the next store. A memory stall leaves the next instruction pending.
The second build shares calls to the same scalar handler inside a page,
preserving each immediate, the live prefix and jump delay slots.
Neither pass adjusts the grant size or uses profile data to choose sites.

| Build | Generated GSU object text, bytes | ARM9 total, bytes | Opening s | Flight s | Flight ms/tick |
| --- | ---: | ---: | ---: | ---: | ---: |
| Register and transfer baseline (`leaf`) | 608,035 | 3,072,120 | 48.666 | 40.132 | 59.46 |
| Page loop and fill restart (`resume`) | 671,023 | 3,135,128 | 48.799 | 39.330 | 58.27 |
| Shared scalar calls (`sharedops`) | 599,447 | 3,063,544 | 48.531 | 39.214 | 58.09 |

The final compiler build saved 8,576 linked bytes and 0.918 s of
flight time against `leaf`. Opening time changed by 0.135 s. These
single runs include layout variation. The flight measurement remains a
workload comparison because the DS reference gate is still failing.

| Work window | Previous page lookups | New page lookups | All switch entries | Scalar instructions |
| --- | ---: | ---: | ---: | ---: |
| Intro 48–1276 | 1,208,788 | 479,910 | 1,148,996 | 232,773 |
| Flight 3794–4469 | 2,399,093 | 602,017 | 2,247,668 | 1,287,574 |

The previous dispatcher selected a page on every switch entry. The
new `page` counter is a subset of `dispatch`. For example, the 32-issue
flight calls still execute 1,855,437 switches, with 453,019 page lookups.
The scalar count is unchanged. The fill restart accounts for 151,425
fewer switch entries in flight. The generated page handles many of the
remaining entries locally, moving part of the cost into the page body.

The outer loop fell from 2.24 to 0.91 modeled ms per flight tick while
page bodies went from 12.23 to 12.61 ms. All generated Super FX code
went from 24.10 to 23.30 ms. The CPU took 12.50 ms, video 5.10 ms and
checkpoints 4.00 ms out of 55.25 modeled ms. Instruction misses rose
from 25,240 to 25,549 per tick. Data read and write misses fell to
8,008 and 9,539. The intro still spent 13.19 ms in generated Super FX
code. The biggest remaining cost is in translated instructions, with
further opportunity at partial entries and exits.

The two new builds matched `leaf` on ordered display hashes in the
opening, flyover, title and flight. They produced identical host work
counts, including guest instruction totals. The `sharedops` run matched
the extended host's phase, counter, buffer pair and GSU retirement
through tick 6044. The diagnostic IRQ and height combination continued
to match all 901 VRAM, palette, GAMEFRAME and page checks. The
unchanged port scheduler still matches 5/226 VRAM and 10/225 intervals.
The isolated ARM9 GSU test passed 14/14, and the span and polygon probes
matched all 1,444 host observations. The ARM9 ITCM end is `0x01ff76a0`
and the heap upper bound before allocations is 372,164 bytes.
The compiler-only control cartridge SHA-256 is
`fa3a36160867deda23c12923f583db9c9ab800dafd5ece68b7345364cdbfc62a`.

### Audio transfer measurements

All three builds below used the same ARM9 ELF (SHA-256
`0245695b5bd02f0d89e3ea03c9e6686ae4207e4b0ff4403c2d95f1353883c35d`),
`SNESDS_SPC_BATCHING=upload`, one screen, stock DS RAM, timed cache
and melonDS interpreter. Times use guest boundaries on the emulated
clock. The extended route includes a long transfer after the scored
flight window. Each column is one run. The experimental switches are
added to `SNESDS_ARM7_CFLAGS` in `tools/env.sh` before `make debug`.

| Elapsed seconds | Control (`sharedops`) | IPL handshake (`handshake`) | Handshake plus grouped polls (`burst`) |
| --- | ---: | ---: | ---: |
| Boot 0–1 | 3.629 | 2.936 | 2.960 |
| Upload 8–9 | 17.716 | 17.356 | 11.977 |
| Opening 48–1272 | 48.531 | 48.514 | 48.632 |
| Title upload 1277–1278 | 8.792 | 8.608 | 5.850 |
| Corneria 3794–4469 | 39.214 | 39.214 | 39.247 |
| Transition 5541–5542 | 16.359 | 15.992 | 10.618 |

`SNESDS_ARM7_IPL_HANDSHAKE=1` accelerates a verified boot ROM loop.
During 8–9 the boot ROM was hidden in all 1,407 packet requests.
The ARM7 profile showed no calls to `TryIplByte` there, so the small
change in that window cannot be credited to the handshake.
`SNESDS_ARM7_PACKET_BURST=1` groups polls until an observable output in
a sound RAM driver. In 8–9 it ran 44,626 times. SPC interpreter entries
fell from 367,376 to 99,660. ARM9 spent 486,370,573 modeled cycles
inside the packet fence, down from 845,876,298. The ordinary read
fence count remained 17,230. The later transition completed all 1,440
packet fences. Changing polling saved time on the uploads. Steady flight
and opening times were within 0.3% of the handshake run.

The no-input 6,700-refresh runs reported the same 1,019,473 polls,
78,013 payload units, 2,479 chunks, 129 acknowledged writes, 28,110 live
reads and zero ring stalls. Peak published queue depth was 23 words
with the handshake and 24 with grouped polls. The two runs reached
different guest ticks over those refreshes. Ordered display hashes
matched the previous port in all four windows (410, 145, 42 and 225).
All 6,836 watched flight-route boundaries matched the extended host
trace on phase, game counter, page pair, fault fields and GSU retirement.
The original reference timing and VRAM discrepancies remain.
These checks do not establish sample-level or physical DS audio parity.

To reproduce, run the intro procedure and `FRAMES=23500 sh
tools/cadence/flight.sh` after generating the host route. Use the
runner's `--profile-arm7` with `--arm9-profile` and `--profile-window 8:9`
to count actual function entries against `build/arm7-stock/arm7.elf`.
For ARM9 fence attribution, follow the caller procedure in
[the flight guide](../tools/host/CORNERIA.md) for 8–9 and 5541–5542.
Run `sh tools/spc7_packets_test.sh` in the shared platform checkout for
the independent comparisons. The sound RAM tests covered 61,440
prefixes of up to 256 polls, 480 complete requests and 400 timeouts,
including timer waits, port resets, swaps and sleep. Normal and sanitizer
runs matched individual beats. The grouped-poll test cartridge SHA-256
was `f8bae6ff4916ed5022f4f4d0f602f722f7f9f4bc2d06b67be3d78407db5599e6`.

### Separate fast-boot placement preview

A temporary ARM7 build combined the grouped polls above with only the
upload code placement from the local `fast-boot` worktree. It used
`arm7.ld`, `dsp7.c`, `spc7.h`, the IPL quiet helper placement and
the initialization copy from that experiment. The ARM9 ELF matched
`burst`. ARM7 copied 6,712 bytes to `0x06000400..0x06001e37` after
the shared header became visible. The 8 KiB reservation follows the
1 KiB PCM index and reduces space for decoded audio by 8 KiB.
The preview placed `PushPort`, `PacketWrite`, `TransferPackets`,
`BurstPolls`, `Spc7IplQuiet`, `SkipIplPolls` and `TryIplByte` there.

| No-input window | Grouped polls | Grouped polls with ARM7 VRAM |
| --- | ---: | ---: |
| Upload 8–9 | 11.977 s | 9.715 s |
| Opening 48–1272 | 48.632 s | 48.632 s |
| Title upload 1277–1278 | 5.850 s | 4.686 s |

Both runs used the same timed 4 MiB interpreter settings. In 8–9 both
recorded 44,626 calls to `BurstPolls` and 99,660 SPC interpreter entries.
The packet fence cost fell from 486,370,573 to 332,870,129 modeled
ARM9 cycles. All seven counters at 6,700 refreshes and the ordered
opening, flyover and title pictures matched. No physical console,
waveform or Corneria run was measured for this preview. Keep the
placement optional pending checks of cache capacity, playback and
hardware access timing. Preview cartridge SHA-256
`e72f3f07b9278a292400de3c3a43dcce8f6118da3fa20a6a39b6e7cfbc82a64c`.

The worktree's separate multi-byte IPL engine passed its existing
20,000 trials (706,585 bytes). A new synthetic test exposed a stale
decision when the first store clears CONTROL at `$F1` and unmaps the
boot ROM. Sound RAM then echoes a token and stops at `$FFF3`. The
computed path returned two acknowledgments and wrote `$77` to `$02F2`.
The interpreter returned one acknowledgment and timed out after 256
polls. Rechecking ROM visibility on each entry into the computed engine
matched the interpreter in the isolated test. The shared test
`unmap_during_packet` now exercises that boundary. Only the existing
single-byte IPL engine was used in the placement preview.

The same mid-packet case reproduced against `snesrecomp-nds`
`fast-boot` commit `b84c59c`. The computed path stopped the test at
PC `$FFEE` with two acknowledgments. The scalar CPU halted at `$FFF4`
after the STOP opcode. An isolated check of `s_rom_readable` at each
call to `IplBytes` reproduced the scalar outcome. Both versions passed
the branch's original 20,000 random trials, so keep the mid-packet
regression alongside them. The [integrated build](#integrated-fast-boot)
now runs that test for both handlers. The VRAM measurements above apply only
to the placement preview.

### Integrated fast boot

On 2026-12-17 the shared ARM7 code combined the multibyte IPL engine
with sound RAM burst polling. It rechecks the mapping at entry to each
computed run, excludes I/O stores from the run and preserves individual
polls when a request fails its guards. The mid-packet regression above
now gets one acknowledgment and a timeout in both handshake modes.
The randomized full-interpreter comparison covered 706,585 bytes across
20,000 trials, including 640,651 computed bytes. The reset test computed
18,839 of 18,840 bytes and compared each packet to individual beats.
The host tests also passed with AddressSanitizer and UndefinedBehaviorSanitizer.

The port enabled `FAST_BOOT=1` in both Make targets until 12-18. Since then
`UPLOAD=1` sends the boot list natively and turns it off
([loading](#planet-zoom-loading-and-the-checkpoint)). It sets
`SNESDS_ARM7_IPL_HANDSHAKE=2` and `SNESDS_ARM7_UPLOAD_VRAM=1`.
`FAST_BOOT=0` uses the previous single-byte handshake with the full
sample cache. Both use `SNESDS_SPC_BATCHING=upload` and
`SNESDS_ARM7_PACKET_BURST=1`. General audio polling remains in lockstep.
The shared library leaves the new options off for other ports.
The stock linker placed 8,040 bytes at `0x06000400`, including stubs,
after the 1 KiB PCM index. The PCM data now begins at `0x06002400`.
This costs 8 KiB of decoded samples. The linker enforces the limit.

The local `fastmain` run used the [signed byte control](#signed-byte-reductions)
options. The generated CPU and Super FX sources and replay inputs
matched the saved `clockbyte` run. Both used the timed 4 MiB interpreter
with JIT off. The DS image and ARM9 ELF hashes changed, so these are
whole-build results. The earlier 8–9 profile found the boot ROM hidden.
Treat this result as a combined upload and code placement change.
It does not establish that the IPL engine alone accelerated that window.

| Matched boundary or window | Saved `clockbyte` | Integrated `fastmain` |
| --- | ---: | ---: |
| No input, guest 0–54 before opening | 18.670 s | 15.310 s |
| Upload 8–9, included above | 13.738 s | 11.428 s |
| Opening 54–1811 | 41.788 s | 41.821 s |
| Title upload 1823–1824 | 6.092 s | 4.904 s |
| Opening through title 54–1990 | 53.185 s | 52.015 s |
| Corneria route 0–4951 including approach | 214.334 s | 200.511 s |
| Scored flight 4951–5851 | 28.633 s | 28.633 s |

These times use differences of ARM9 timestamps divided by 67,027,964.
They exclude emulator launch and time before the first guest boundary.
The no-input run lasted 6,700 display scans and the flight check lasted
17,000 scans. The control ran longer after the scored flight.
Ordered top-screen hashes matched over opening, flyover, title and
flight (411, 145, 42 and 226). All seven intro audio counters matched,
including zero ring stalls. The host reports matched through 2,400
intro and 6,010 route ticks. All 901 aligned flight checks passed.
The opening still has only 359 of 408 exact GAMEFRAME intervals against
the original. No physical DS or audio waveform comparison was performed.

The debug image SHA-256 was
`b75b6367fa884ca4857f641a7198e8825b8d559f2aea2032a515bbeb2e73c28e`.
The `fit` result left 77,604 bytes of heap and used 32,416 bytes of ITCM.

### Interior dispatch experiment

The `tails` prototype grouped plain single-byte interior entries into
address-indexed continuations to compiled operations on dense pages.
The host recorded 1,943,017 flight dispatches versus 2,247,668. All
other per-site instruction counts matched. The GSU object grew from
599,447 to 629,905 bytes. Flight instruction misses increased from
25,552 to 26,542 per tick. Opening time increased from 48.632 to
49.620 seconds and flight time from 39.247 to 40.266 seconds. Ordered
pictures matched the previous port. The prototype was removed and the
direct-call compiler restored. The reference discrepancies above still
apply.

### Register families, flag lifetimes and ROM reads

Use the same `make debug`, stock 4 MiB timed melonDS interpreter,
no-input opening and eight-input flight procedure as `burst`. The
default O1 compact configuration, polygon hook and ARM7 image stayed
fixed. Each measurement used the same output path. These names identify
saved counters from successive builds.

| Build | ARM9 text + data + BSS (bytes) | Opening 48–1272 (s) | Flight 3794–4469 (s) | Flight instruction misses/tick |
| --- | ---: | ---: | ---: | ---: |
| Grouped audio polls (`burst`) | 3,063,544 | 48.632 | 39.247 | 25,552 |
| Shared scalar register families (`families`) | 3,052,144 | 48.968 | 39.113 | 25,371 |
| Branch and slot flag proof, preliminary (`flagflow`) | 3,058,256 | 48.582 | 38.712 | 24,347 |
| Final flag proof and latch order (`latch`) | 3,060,024 | 48.815 | 38.812 | 24,621 |

The compiler shares the same operation across register indices, leaving
48 linked scalar handlers (5,684 bytes) from 213 (22,004 bytes). The
additional flag and read-order checks spend some of that space. The
final GSU object is 595,883 bytes and 1,258 direct edges qualify to
defer flags. The combined change saved 3,520 linked bytes and 0.435 s
in flight. The opening took 0.183 s longer. These single measurements
remain sensitive to code placement.

In flight the model attributes 12.29 ms/tick to generated Super FX page
bodies, 2.67 to scalar operations, 0.93 to the outer dispatcher, 4.96
to the packed 65C816 executor, 2.80 to the checkpoint callback and 1.30
to CPU block tracing. Those are selected costs from a modeled 54.70 ms
out of 57.50 elapsed per tick. The normal build still issued 375,174
GSU grants. See [the separate CPU timing diagnostic](../tools/cadence/irq/README.md#static-timing-results)
for a different scheduling experiment and its unresolved assumptions.

The final build retained the same ordered 410 opening, 145 flyover,
42 title and 225 flight pictures as `burst`. The DS phase, game frame,
buffer pair, error indicators and GSU retirement matched the extended
host log through tick 4,991. The host pixel and polygon probes matched
all 1,444 observations. Normal guest work retained 105,158,200 intro
and 51,408,785 flight instructions. All seven ARM7 counters matched,
including peak queue occupancy and zero ring stalls. This tests
neither waveform identity nor physical playback.

Against the original reference the opening reached 60.03% of target
speed. Flight took 38.812 s for 225 updates versus 14.975 s in the
reference. Only 10/225 intervals and 5/226 VRAM snapshots matched.
The 226 palette and page pairs still matched. Flight time is useful
for workload comparisons only. The `latch` cartridge has SHA-256
`87418e0abb13b1afcf24d0723e3af9798d6894a2b9ba14c9eef2e23ce8a583e7`.

### Clocked stock comparison

These measurements use the [clocked replay](../tools/cadence/README.md#clocked-replay).
The reference is Snes9x with the original scene pacing. Times are seconds
of modeled DS time between the matching guest states in melonDS interpreter
mode with stock 4 MiB and timed caches. Every row uses the existing
polygon hook and upload-only ARM7 audio. No replay inputs, scene numbers
or measured instruction counts select the runtime policy.

| Run | ARM9 bytes | ROM cache | Opening | Flyover | Title | Flight | Flight card reads |
| --- | ---: | --- | ---: | ---: | ---: | ---: | ---: |
| Original-speed reference | | | 29.302 | 11.847 | 2.063 | 14.975 | |
| Initial scheduling trial (`boardclock`) | 3,100,952 | 19 × 8 KiB | 59.456 | 24.256 | 3.432 | 50.346 | 2,408 |
| Compact costs and line deadlines (`clockcache`) | 3,098,328 | 21 × 8 KiB | 59.978 | 24.687 | 3.447 | 47.070 | 1,586 |
| Same cache capacity with smaller pages (`clock4k`) | 3,098,848 | 42 × 4 KiB | 59.828 | 24.671 | 3.433 | 43.376 | 24 |

The comparison uses the same two reference endpoints per window. In the
opening the previous `latch` schedule used 1,224 ticks, the clocked one
1,757 and the reference 1,761. Flight changed from 675 to the reference's
900 ticks. A shorter time per tick can hide slower progress. Earlier
flight results using 675 ticks missed most original intervals and VRAM
snapshots. Keep both schedules visible while the opening remains inexact.

**Schedule and memory.** The optional `--clock-header` lookup charges
each executed CPU span using its entry flags and actual successor.
The port also accounts for IRQ blocks, ordinary DMA while GO is low,
refresh and HDMA. The runtime records line costs during scanout. The
GSU earns line credit and can keep running across raster boundaries.
A deferred check is valid only before the next possible credit or period
boundary at the current rate. Synchronous waits always bypass that check.
The [IRQ probe](../tools/cadence/irq/README.md) documents assumptions
about grants, clock estimates, simultaneous bus use and overruns.

The first attempt exceeded the stock link limit by 26,308 bytes.
`SNESDS_STOCK_RASTER_RESERVE=1` moves 98,816 bytes of double-buffered
palette tables into 104 KiB of the primary ROM cache. The ARM7 ring,
PCM storage, tile staging and stack sizes are unchanged. The first
clock tables used 135,916 bytes. The revised generator stores operand
lengths and shares the same cost across different successors. It
widens tables when values exceed the compact form. The later builds
use 118,940 bytes after adding two object roots, a separate 2,048-byte
cache of validated cost lookups, and a 16 KiB secondary ROM cache.

During flight `boardclock` called the master-clock inverse 385,196
times, falling to 46,698 with deadlines. Software division calls across
the profile fell from 2,213,161 to 42,487. Caching block costs alone
has no demonstrated win. In the opening the separate retirement and
miss handlers together used 2.86 modeled ms per tick compared with
2.60 in the earlier combined handler. Cost packing, code placement,
dispatch coverage and the ROM cache changed together in that comparison.

**ROM granularity.** The `clockcache` and `clock4k` runs hold the secondary reservation,
code generation, GSU object and ARM7 configuration fixed. Changing page
size and the DTCM index from 128 to 256 entries cut 3.694 s (7.8%) from
the measured flight. The [pager replay](../tools/host/CORNERIA.md#rom-cache-sizes)
predicted all three measured card-read counts. At 168 KiB, run
`sh tools/host/pager.sh 4 168` to reproduce 24 flight loads and
292 total loads through tick 6,010. Only the clocked build uses this
layout. In `clock4k` the ARM9 linker ends at `0x022ebb24`, leaving
320,732 bytes below `0x0233a000` before heap allocations.

In `clock4k` flight takes 48.20 ms per guest tick, or 5.19 updates/s against
the reference's 15.02. Modeled exclusive `cardRead` cost fell from
3.407 to 0.026 ms per tick. Remaining costs include 6.88 ms in
generated Super FX page bodies, 4.51 ms in the checkpoint callback,
5.47 ms in span retirement and the lookup miss path together, 1.09 ms
in CPU block tracing and 3.89 ms in the packed CPU executor. These are
selected model costs. The 24 reads leave little further opportunity in
this flight. Reducing clock lookup and checkpoint work while preserving
device boundaries is the next scheduler target.

At 6,700 no-input refreshes `clockcache` and `clock4k` observed the
same 1,048,197 combined packet polls and live reads, peak queue depth
22 and zero ring stalls. The counts shifted from 1,019,473 polls and
28,724 live reads to 1,019,259 and 28,938. The packet path declines
speculative reads into uncached pages. Different packet boundaries
are possible. These totals cannot establish audio output equality.


**Verification.** The host matched all 408 opening picture changes,
1,017 ordered VRAM changes and 359 of 408 update intervals. The title
matched 41 of 41 intervals. The opening command must continue to flag
the timing mismatch. Completed LCD scans can include an earlier image
at entry or an intermediate palette change. The first title image in
the measured window may still be black. Consecutive duplicate scans
are collapsed for comparing DS runs.

Corneria matched all 225 update intervals, 226 phase-six samples and
901 aligned game counters, VRAM checksums, palette checksums and page
pairs on the host. All 900 host/reference intervals agreed on whether
the picture changed. The phase matched at 879 samples and GSU RAM at
351. The recorders observe different raster positions. These two state
differences remain unresolved. The interpreter checks six watch words
against the host and counts top-screen changes separately. The
`clockcache` and `clock4k` runs matched all six values for 2,640 no-input ticks
and all 7,205 common flight-route ticks. Their ordered DS hashes agreed
for the 411 opening, 145 flyover, 42 title and 226 flight images. The
flight had no black scans.

The extended first run stopped after the scored window at tick 7,390.
The object directory at `$00:A99D` references `$08:D414`. The next
failure at tick 7,421 reads `$06:A8BF` through the selector table at
`$1F:D18E`. Both are ordinary decode roots, with indexed callback
discovery in bank 08. No replacement routines were added. The extended
host run reached tick 8,000. The `clock4k` ARM9 run
matched its watched fields and input through tick 7,796, past both
previous stops.
All 2,400 host reports matched the span and polygon comparisons.
The original schedule still reproduced the saved 1,444 intro, 650
Start and 4,470 flight ticks. Reaching this route does not establish
coverage for an entire game. The compiler still lists 77 unresolved
indirect sites. Hardware speed, precise audio timing and pixel parity
remain unverified.

| Debug cartridge | SHA-256 |
| --- | --- |
| `boardclock` | `72fe6d64efa08697bbc8b66f0f1b2faedb073a2ddd1cafce129cddb179915703` |
| `clockcache` | `77f836c494f719e93db74ac483209f5d3575eeb0fcca78d1922c80549b633fa9` |
| `clock4k` | `ddb43775200055632d6820fdad5e33a5b4d7a2689849c13a66b941f380133076` |

### Cost of CPU checkpoints and Super FX execution

All rows use the 168 KiB cache with 4 KiB pages and the same two
[clocked replays](../tools/cadence/README.md#clocked-replay). Use the
verified game intervals above for comparison. The display count printed
by the emulator measures a different quantity. Each row is one timed run.

`clockhint` tags literal packed and native block heads with a one-byte
rank in the compiler's clock table. A zero rank keeps the PC lookup.
The port removes the previous memo and saves the incoming token before
the callback ends. The current width, direct page, data bank and actual
successor still control the charge. This build also pairs compatible
high-byte ROM reads on the GSU and inlines a small flag calculation.
The flight executed 191,168 ROM pairs, up from 121,489, with the same
50,810,625 GSU instructions.

`clockword` puts the charge, length, penalty index and continuation in a
single word. The scheduler keeps grant issuance separate from the common
checkpoint path. Generated GSU pages also reuse the RAM bank pointer and
mirror mask and address fixed low words directly. These changes ran
together. The table cannot attribute the elapsed improvement to one
change. Host tests compared the direct and ordinary timing lookups across
all 43,004 rows with 1,032,096 checks and no differences.

`clockitcm` changes only placement. The previous build kept the eight-byte
wrapper in ITCM. The shared Super FX list now also requests the tagged
entry when present. The clocked port includes the checkpoint and retirement
callbacks in the trial link. ITCM use rose from 30,096 to 31,440 bytes of
32,768. The generated CPU and GSU sources, GSU object, timing header and
ARM7 ELF matched `clockword` byte for byte.

| Timed build | ARM9 bytes | Opening (s) | Flyover (s) | Title (s) | Flight (s) | Flight updates/s |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Original speed | | 29.302 | 11.847 | 2.063 | 14.975 | 15.02 |
| Earlier scheduler (`clock4k`) | 3,098,848 | 59.828 | 24.671 | 3.433 | 43.376 | 5.19 |
| Tagged entries and GSU latch pairs (`clockhint`) | 3,100,464 | 59.021 | 24.232 | 3.435 | 42.890 | 5.25 |
| Direct charges, split scheduler and RAM reuse (`clockword`) | 3,096,328 | 56.493 | 23.309 | 3.321 | 40.568 | 5.55 |
| ITCM placement (`clockitcm`) | 3,096,360 | 54.786 | 22.653 | 2.754 | 38.528 | 5.84 |
| Additional object entry (`clockroot`) | 3,096,520 | 54.871 | 22.703 | 2.754 | 38.645 | 5.82 |
| Fused checkpoints, span links and video changes (`clockfast`) | 3,121,000 | 51.271 | 21.372 | 2.756 | 36.891 | 6.10 |
| Time-only lookup and branch decisions (`clocktime`) | 3,111,560 | 50.169 | 20.902 | 2.758 | 35.653 | 6.31 |
| Single-row checks, tile pages and pixel queue (`clockgate`) | 3,111,272 | 47.555 | 19.745 | 2.760 | 33.664 | 6.68 |
| Counted GSU loops and composed CPU IR (`clocktail`) | 3,120,648 | 47.502 | 19.725 | 2.760 | 33.513 | 6.71 |
| Split packed CPU executor (`clocksplit`) | 3,098,480 | 46.295 | 19.158 | 2.762 | 32.411 | 6.94 |

**What the speed percentage measures.** The 34.52% result from
`clock4k` divides the reference's 14.975 seconds by the 43.376 seconds
to advance 225 pictures at GAMEFRAME 402–627. It excludes startup,
the menu and loading before the flight. On `clockroot` the same ratio
is 38.75%. The three consecutive groups of 75 updates took 13.437,
12.421 and 12.787 seconds. Neither profile entered `TransferPackets`
or `SnesDs_Apu7Upload` in this window. The ARM9 audio synchronization
routine `Sync` used about 0.164 seconds across 35 calls on `clockroot`.
This is its exclusive cost, one part of the cost of audio. The earlier
60.03% figure was for the opening on a different schedule.

**Where the ARM9 time went.** These are exclusive modeled ms per guest tick
in Corneria, averaged over 900 ticks. Use `tools/cadence/costs.awk` with
the profile and the symbols from that same link. The page, helper,
scheduler and packed executor columns are subsets of the inside column.
The polygon callback and remaining work are also inside. Outside includes
scanout and video preparation. Elapsed includes time beyond the modeled
instructions. The flight makes 24 card reads in each run through
`clockitcm`, at 0.026 modeled ms/tick.

| Build | Elapsed | Inside RtlRunFrame | Outside | GSU pages | GSU helpers | Scheduling | Packed CPU |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `clock4k` | 48.196 | 39.998 | 6.915 | 6.878 | 7.839 | 12.338 | 3.888 |
| `clockhint` | 47.656 | 39.381 | 6.949 | 6.815 | 7.285 | 11.939 | 4.144 |
| `clockword` | 45.075 | 37.029 | 6.880 | 7.078 | 6.701 | 10.315 | 3.984 |
| `clockitcm` | 42.809 | 34.698 | 6.877 | 7.043 | 6.559 | 8.684 | 3.808 |
| `clockroot` | 42.939 | 34.820 | 6.873 | 7.055 | 6.615 | 8.666 | 3.800 |
| `clockfast` | 40.990 | 33.446 | 6.299 | 6.611 | 6.223 | 8.185 | 3.798 |
| `clocktime` | 39.615 | 32.148 | 6.256 | 6.633 | 6.322 | 6.788 | 3.847 |
| `clockgate` | 37.404 | 30.505 | 5.575 | 6.643 | 6.140 | 5.611 | 3.775 |
| `clocktail` | 37.237 | 30.291 | 5.591 | 6.548 | 6.083 | 5.558 | 3.848 |
| `clocksplit` | 36.012 | 29.102 | 5.597 | 6.467 | 6.005 | 5.531 | 2.795 |

Moving work into a page can increase its exclusive cost while reducing
the time spent in its callees. The GSU page plus helper totals fell
from 14.717 to 13.602 ms/tick across these first four builds. The
placement-only change reduced instruction misses from 17,417 to 15,562
per tick and saved 2.039 seconds in flight.

**Extended dispatch check.** An additional host run reached a missing
object initializer at tick 8,607. The `$70` commands at `$0D:8D57` and
`$0D:8D68` select record `$7E`. The code at `$03:F67A` loads the pointer
from `$00:AA35` into the fields later dispatched by `$1F:D32F`. The
`clockroot` build includes the original `$0A:8790` initializer as a
decode root at M=1 and X=0. It matched the first 8,607 host reports
and continued through 9,000. The generator still reports 77 indirect
sites with runtime guards. No new guest routine was replaced.

Each change kept the same 411 opening, 145 flyover, 42 title and
226 flight images in order on the DS after collapsing consecutive
duplicates. The first three tests used 24,200 flight refreshes and
the last used 25,200. The eight Start presses and the 900-tick
scoring interval are identical. `clockroot` agreed with the extended
host watches through tick 8,805, including the new initializer. The
6,700-refresh intro still returns a failed interval check. All 1,017
ordered opening VRAM states matched on the host, but only 359 of
407 phase 06 intervals agreed. See [the phase probe](../tools/cadence/irq/README.md#opening-phase-timing)
for the difference between sample position and actual early or late
picture changes.

The final clock table has 43,006 rows. Its direct and ordinary formats
agreed on 1,032,144 combinations of entry, width, data bank, direct page
and successor. The independent live decoder also matched all 9,516,025
estimated spans on the host route, including 11,657 marked uncertain.
This comparison validates agreement between estimators. It cannot
establish exact hardware clocks. All four 6,700-refresh runs recorded
1,019,259 packet polls, 28,938 live reads and zero ring stalls, with
a peak queue of 22 or 31 words. They used the original ARM7 upload
placement, independent of the [fast-boot preview](#separate-fast-boot-placement-preview).
Physical DS performance and audio waveform parity remain unverified.

| Debug cartridge | SHA-256 |
| --- | --- |
| `clockhint` | `23afc7f9398ccbfe92a20e8e1588ddb0389a98954442ab6402c909615dc877f4` |
| `clockword` | `596c6db18fe52f2d5a38e5feff913be8cec07558d43ce2b8a9b9be8681f96ffe` |
| `clockitcm` | `a7a0f1b5932aeaac27639cdcc5a94ef629573c5211eb761267577eaf09de52c8` |
| `clockroot` | `42ede684493429da3a821629bba0ad2f84fb77cda3781de0df97d0a9ec195759` |
| `clockfast` | `ed829670552d2c3048c5c14a6a313334f6a8cc9c8371a02b5e2ef46d40ebe6e0` |
| `clocktime` | `8462f78744f61ae504c3bc33cf2fc2a61c59e7d755effc619b06703c1afdab4f` |
| `clockgate` | `c786a9c4b3b265062d8da4cd83cf12026e8d6017e320456accd0325b462f5124` |
| `clocktail` | `602794ce4caf1f6cbd88c06c299dc87ffa5bcec00a86050bbaf9f513f3c8b1bf` |
| `clocksplit` | `d7a70a490560212b8e294fc4e9cff7df840d530bc1fa27f723db9c9a8b8f9a14` |

### Separating startup from sustained flight

The [clocked replay](../tools/cadence/README.md#clocked-replay) reports
the time before each scoring window separately. For `clocktime`, guest
tick 0 to 54 took 19.042 seconds on the no-input route. The opening
then ran at 58.41% of the original and the title window at 74.82%.
The opening still fails the interval check. The 1,017 VRAM states
remain in order and 359 of 407 phase 06 intervals match.

On the controller route, the 241.983 seconds before tick 4,951 include
audio startup, menus, scripted waits and the approach. None of that
time enters the flight score. The next three groups of 75 completed
updates took 12.406, 11.418 and 11.830 seconds. The 225 updates ran
at **42.00%** of the reference speed. Neither new profile entered the
startup transfer routines during the scored flight. Moving all the
measured timestamps after guest boundary zero forward by ten seconds
changed only the excluded time in the `clockfast` report. An injected
fault at tick 5,900 still failed the replay.

`clockfast` combines several changes, so its 1.754 second gain over
`clockroot` is a group result. The clock header uses 64 groups of 256
positions with direct costs. A guarded callback retires ordinary spans
without entering the scheduler if no event is due. Observers, pending
interrupts, polls and transitions retain the full callback. The GSU
register state, pending block, gate and site filter use ARM9 DTCM.
Board RAM and watched fields remain in main RAM. The runtime handles
completed single-row HDMA transfers and adjacent window bounds more
directly. The DS renderer also avoids expanding constant scanline data.

The Super FX compiler can link through a complete LOOP/PLOT span to
the next native region. In the independent decoder run, dispatches fell
from 742,131 to 670,669 while 50,810,625 instructions and 42,798 grants
were unchanged. `clocktime` also carries a static branch decision across
its delay slot and shares a time-only ARM checkpoint lookup in ITCM.
This drops a 12,680-byte instruction-count table. The linked footprint
fell by 9,440 bytes after other code and placement changes.
The GSU page profile shows fewer PC-relative literal loads (4.74 to
2.91 million) and CLZ instructions (1.25 to 0.54 million), but slightly
more total instructions in these pages (113.26 to 113.90 million).
The clearest gain between those two builds was in CPU and GSU
scheduling, down 1.397 modeled ms per guest tick. The ARM9 `Sync`
routine accounted for 0.170 seconds in 35 calls in the last flight.
These are exclusive costs. The branch change has no isolated speed
result.

For both test builds all 226 distinct LCD images matched the previous
build in order. The host matched the reference at all 901 aligned
counter, VRAM, CGRAM and buffer-pair samples. The phase and GSU RAM
comparisons still match only 879 and 351 samples at different raster
positions. ARM9 input and all six watches agreed with the host through
tick 8,876 on `clockfast` and 9,058 on `clocktime`. Both host traces
matched through 9,780. The comparison uses the same 6,700 and 25,200
refresh limits. Neither audio waveform parity nor physical DS speed
has been verified.

### Single-row charges and counted loops

`clockgate` handles a complete one-row charge inside the ARM checkpoint
and retries the original token for unhinted or multi-row spans. It also
retains dirty information for both DS character pages, uses sparse updates
for compatible split layers and rotates the Super FX pixel queue without
a library copy. Relative to `clocktime`, the 225 flight updates took
1.990 seconds less. Scheduling dropped 1.177 modeled ms/tick and work
outside the game loop dropped 0.681. This is a combined measurement.

`clocktail` adds `-fcomposed-ir` for the CPU and native counted loops for
the GSU. The compiler found 10 candidates covering 39 regions and 253
guest instructions. The host flight entered three of them for 72,271
accelerated iterations. Local register definitions rose from 5,058,053
to 5,827,973 in the same 50,810,625 guest instructions. The generated
ARM Super FX object grew by 2,532 bytes. Dynamic instructions inside its
pages fell from 113.90 to 110.29 million. The 0.150 second flight gain
is small enough for layout effects to matter. These runs do not measure
the CPU pass and GSU pass independently.

Both builds matched the previous 411 opening images and 226 flight
images in order after collapsing repeated displays. The six ARM9 watches
and keypad input matched the extended host log through tick 9,699 on
`clockgate` and 9,719 on `clocktail`. All 9,516,025 clock estimates
agreed with the independent decoder. The 11,657 uncertain estimates
and the opening's 26 early and 22 late intervals remain. The decoder
tests internal consistency. Neither this check nor identical image
order verifies timing on hardware.

### Split CPU executor in fast memory

`clocksplit` was the first split [clocked build](../tools/cadence/README.md#clocked-replay).
The 59,176-byte ARM executor in `clocktail` exceeded the entire 32 KiB
instruction TCM. The manual trial used `--experimental-packed-fast-count=72`
and `--experimental-packed-secondary-calls`. The shared planner now derives
that cutoff. Static operation counts select the primary handlers. The
remaining 359 use separate functions. The verified plan gives the
8,504-byte primary executor the ITCM slot previously
requested for the 10,072-byte scanout driver. The per-line capture,
PPU helpers and scheduler retain their placement. The shared `fit` pass
reports 30,656 ITCM bytes used and 75,940 bytes of free heap, up from
55,340 bytes of heap. Both tests keep the same single DS display path,
audio settings, guest inputs and GSU instruction totals.

| Exclusive flight cost per guest tick | `clocktail` | `clocksplit` |
| --- | ---: | ---: |
| Packed CPU including secondary handlers | 3.848 ms | 2.795 ms |
| ARM9 steps in that group | 93,414 | 93,876 |
| Instruction misses in that group | 2,257 | 405 |
| Scanout driver | 1.275 ms | 1.395 ms |
| Elapsed | 37.237 ms | 36.012 ms |

The split kept a similar number of executed steps while reducing
instruction misses. In flight the Super FX pages and helpers still take
12.472 modeled ms/tick. CPU and GSU scheduling costs another 5.531,
native CPU bodies and compact helpers 2.666, bus and mapped ROM 2.146,
and the polygon callback 0.887. These are exclusive costs. A helper's
own time excludes anything it calls. The original 900-tick interval
allows 16.64 ms/tick in total. Even eliminating the entire polygon
callback would leave most of the gap.

The original-speed comparison reached 63.29% for the opening and 46.20%
for flight. The three successive flight splits took 11.303, 10.394
and 10.715 seconds. All 226 distinct flight images matched `clocktail`
in order. The host matched all 901 aligned reference video samples.
The DS watches and inputs matched the extended host through tick 9,902.
The strict opening window ended on 410 distinct LCD images. Its final
transition landed on refresh 4,066, one refresh after the boundary.
Including one following scan for both builds gives the same ordered
411 images. This does not change either speed score or repair the
359/407 opening interval check. Audio counters reported zero ring
stalls. Hardware speed and audio waveform parity are still unverified.

### Reproducing the split automatically

`clockauto` uses the ordinary [clocked command](../tools/cadence/README.md#clocked-replay)
and `FIT=1`. There is no per-game cutoff or list edit. The first report
records 431 handler templates. `fit` estimates 138 bytes per handler by
rounding up the unsplit size divided by 431. Preserving existing ITCM
headroom gives a budget of 10,072 bytes. The selected 72 handlers account
for 49,314 of 58,439 static uses (84.4%). These counts are independent
of the replay. The second link checks the measured primary code size.

The build reproduced the generated C, ARM7 and ARM9 ELFs and debug
cartridge byte for byte. The debug SHA-256 was
`d7a70a490560212b8e294fc4e9cff7df840d530bc1fa27f723db9c9a8b8f9a14`.
Both saved interpreter manifests verified against that cartridge.
The results above therefore apply to the automatic build too. This
was one timed configuration. It does not establish an additional gain.
Compare the initial plan in `build/fit/program.json.fit.json` with
`build/game/fit.json`. The latter reports 77,516 bytes available in the
trial. Moving the driver back to main RAM leaves 75,940 bytes in the
strict final map. Use the final map for memory decisions.

The separate `clockthumb` trial changed the generated Super FX pages
from ARM to Thumb at the same `-Os` level. The ARM9 footprint fell
140,040 bytes. Despite lower instruction misses, the opening took
47.719 s and flight took 32.778 s. All 226 distinct flight images
matched in order, and the extended CPU checks agreed through tick 9,567.
The project retains the faster ARM pages.

### Counted ROM stream trial

The `clockstream` trial used the automatic CPU layout and a compiler
pass for consecutive Super FX ROM latches across complete loop trips.
The compiler selected nine loops spanning 479 guest instructions.
Six ran in the scored flight, accelerating 99,262 iterations in
addition to the existing 72,271 counted tails. The initial profiler
shared the `loop_tail` label. The counts above use the disjoint entry
lists in the GSU report. Current profiling reports `rom_stream` separately.

| Flight measure | Automatic `clocksplit` | `clockstream` |
| --- | ---: | ---: |
| Guest GSU instructions | 50,810,625 | 50,810,625 |
| ARM9 steps in GSU pages and helpers per tick | 345,800 | 331,663 |
| Instruction misses there per tick | 7,346 | 7,904 |
| Modeled time there per tick | 12.472 ms | 12.616 ms |
| Opening | 46.295 s | 46.429 s |
| Flight | 32.411 s | 32.628 s |
| Final free heap | 75,940 bytes | 68,868 bytes |

All 226 flight images matched in order, as did all 901 aligned reference
samples. The ARM9 state watches and keys agreed with the host through
tick 9,889. The opening retained the same 359/407 phase intervals.
Fewer instructions came with more instruction fills. These single runs
show no net gain. The compiler keeps the extra copies behind
`v2regen gsu --experimental-rom-streams` and the port uses the smaller
ordinary build. The trial cartridge SHA-256 was
`0875fef1cc983124a5cde8c84ca43d7bc40c64f7a2efe1b23f78f91ae964e69a`.

### Restored clocked cartridge

The comparison build, `clockrestore`, keeps automatic placement and leaves
the ROM stream experiment off. The generated C and ARM7 ELF matched
`clocksplit`. The ARM linker changed the order of several interworking
stubs when dropping the unused stream helper. The debug SHA-256 changed
to `ed8a5bd221dc5efc51d9e05eaa5c1540aec33b57b205756984e506b5fd5b2686`,
so both stock 4 MiB interpreter runs were repeated. The ARM9 uses
3,098,480 bytes, with 30,656 bytes of ITCM and 75,940 bytes of free heap
in the final link.

| Scored window | Original seconds | DS seconds | Original speed |
| --- | ---: | ---: | ---: |
| Opening | 29.302 | 46.262 | 63.34% |
| Flyover within opening | 11.847 | 19.142 | 61.89% |
| Title | 2.063 | 2.762 | 74.71% |
| Corneria, 225 updates | 14.975 | 32.411 | 46.20% |

The opening retained its known interval failure. The 900-tick flight
window still costs 36.012 ms/tick against 16.639 ms/tick. The
[3D feasibility check](../tools/gpu/README.md#flight-budget) separates
drawing, command submission and work the guest still observes.
It estimates about 7% potential recovery of the flight gap under
optimistic assumptions. Physical hardware and audio accuracy still
need verification.

### Signed transform measurements

The [geometry report](../tools/gpu/README.md#earlier-geometry-work)
compares instructions in a temporary object with the ARM9 code before
using line numbers to attribute cost. Its measurements never feed
placement. The signed-byte helper now copies the byte representation
to an exact-width signed value. That allows the ARM compiler to use a
signed load when it sees a suitable operand. All 256 values passed the
independent conversion check. A separate C11 and C++ check covered
all 65,536 pairs of byte factors.

The `clocksigned` build used the same generated C and ARM7 image as
`clockrestore`. Its ARM9 shrank by 1,312 bytes to 3,097,168 bytes.
In the 900-tick Corneria window, the transform cases dropped from
8,590 to 6,780 ARM instructions per tick and from 0.403 to 0.323 ms.
Across all generated GSU pages, misses rose from 6,063 to 6,234 per
tick and the total grew from 6.467 to 6.526 ms/tick. The matched flight
took 32.428 s, one DS refresh longer. The opening took 46.480 s. This
is a size saving with no demonstrated game speedup. The 410 distinct
opening images and 226 flight images matched the preceding build in
order. The known opening interval failure persisted.

### Shared timing rows

The `clockvectors` cartridge keeps the signed-byte helper, the same
automatic 72-handler placement, and the same generated Super FX C and
ARM7 ELF. The compiler counts how many decoded PCs use each complete set
of four M/X costs. It assigns the first 127 sets a direct index. Other
sets resolve through a 256-byte map. The compiler considers this option
only with `--clock-hints` and compares both supported table sizes before
selecting it. Dynamic PCs, continuations and missing widths still use
the same timing and failure rules. The DS packer preserves the full
token for cached records too. The measured build uses resident records.

The 12,724 distinct starts led to 3,169 distinct timing rows. The
time-only PC and cost tables use 78,516 bytes including the new map,
down from 83,488 bytes. The linked ARM9 uses 3,092,248 bytes, with
30,696 bytes of ITCM and 82,212 bytes of free heap. The debug SHA-256 is
`fb65d5a39d3c6fc81662520a317adf52a8acff47237024657b5df031630832aa`.

Two C checks each made 2,064,288 comparisons with the previous
unhinted estimator. They covered all 43,006 decoded rows with all
four M/X inputs, both D penalties, both DB classes and three successors.
The checks extracted 11,541 distinct literal tokens and reconstructed
the rest from the dense lookup. They agreed on success or failure,
clocks and instruction counts in the direct and dictionary formats.
The [independent decoder](../tools/cadence/irq/README.md#check-compiler-clock-estimates)
also matched 9,516,025 spans without misses or differences. It shares
the same D and DB assumptions and marks 11,657 spans as uncertain.

| Matched window | Original s | Signed math s | Shared timing rows s | Original speed |
| --- | ---: | ---: | ---: | ---: |
| Opening | 29.302 | 46.480 | 46.128 | 63.52% |
| Flyover within opening | 11.847 | 19.292 | 19.159 | 61.83% |
| Title | 2.063 | 2.762 | 2.762 | 74.70% |
| Corneria, 225 updates | 14.975 | 32.428 | 32.060 | 46.71% |

The measured window in the stock 4 MiB timed interpreter excludes
initial audio loading. The opening retains its known timing failure
with 359 of 407 phase intervals exact. All 1,017 VRAM events stayed in
order. The opening retained 410 distinct LCD hashes. The clocked
build remains experimental.

In the two checkpoint functions `cpu_trace_block_clocked` and
`estimate_pending`, charged flight time fell from 4.289 to 3.980 ms/tick.
Data read misses fell from 1,468 to 953 per tick, saving 0.292 ms/tick
in modeled fills. ARM instructions there rose slightly from 155,693 to
155,850 per tick. This gain comes mostly from the smaller number of
cache misses. The complete scheduling group cost 5.181 ms/tick.

The host matched the original at all 901 aligned flight samples and all
225 update intervals. All 226 top-screen hashes matched the preceding
DS build in order. The keys and six ARM9 watches matched the host through
tick 10,002. The original raster-phase and GSU RAM samples still agree
only 879 and 351 times respectively at unaligned observation points.
The [GPU estimate for this build](../tools/gpu/README.md#earlier-flight-estimate)
uses the same 900 guest ticks. No GPU work was enabled in this build.

### Super FX memory and dispatch

The [clocked replay](../tools/cadence/README.md#clocked-replay) uses
`make debug CLOCKS=1 CLIP_HEIGHT=1` with automatic fit and the same
existing polygon callback. These runs used the 4 MiB melonDS interpreter
with timed ARM9 cache and JIT off. No GPU diagnostic code, route data or
manual code placement enters the game. The opening excludes the first
54 guest ticks, including the audio upload. The flight comparison begins
in Corneria and excludes the menus and approach.

| Configuration | Opening s | Flyover s | Title s | First 225 flight updates s | Free heap bytes |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original-speed reference | 29.302 | 11.847 | 2.063 | 14.975 | — |
| Shared timing rows, `clockvectors` | 46.128 | 19.159 | 2.762 | 32.060 | 82,212 |
| Bank links and aligned RAM, `clockbanks` | 45.255 | 18.680 | 2.762 | 31.592 | 95,460 |
| Jump tables and unguarded grouping, `clockgroups` | 46.611 | 19.503 | 2.762 | 32.544 | 92,324 |
| Jump tables with indexed dispatch retained, `clockjumps` | 44.702 | 18.517 | 2.762 | 31.358 | 93,732 |

The board already supplies 32-byte-aligned RAM. The build now requests
`SNESRECOMP_GSU_ALIGNED_RAM=1` in both host and DS programs. Initialization
checks the two-byte requirement stored in the generated descriptor. Known
even literal addresses can use a single halfword access on this target.
Odd words keep the original byte lanes. ROMB still ends a region, but a
valid bank permits an immediate native link. An invalid bank still faults
at the consuming read.

The next change recognizes consecutive IWT R15 and NOP pairs reached
through a byte read into the PC. The generated path executes the original
delay slot before it checks the target and the two additional instructions
of credit. It retains ordinary entries on partial grants, selector changes,
hooks and non-table addresses. The static report found 22 table entries
and 28 checks including short slices. A second pass scores alternate
1 KiB function boundaries on the guest graph. No profiling input is used.

One layout moved the page boundaries by 512 bytes and increased the
static direct edge count from 2,038 to 2,041. That reduced the populated
groups from 25 to 23 in a 384-slot table. The emitter's limit of 16
slots per populated group then selected a switch. This also removed
`sr_gsu_run_indexed` from the automatic ITCM list. The switch alone
took 0.814 ms/tick in flight and was counted under Other in that
profile. The profile recorded 330,418 branches from that switch into
page functions, compared with 268,921 from the indexed dispatcher in
`clockbanks`. These are dynamic counts. The two builds also differ
in generated jumps, so the timing change includes both effects.

The retained placement rule rejects a rotation that would displace an
available index. It kept the original grouping for this program. The
final indexed dispatcher fits in ITCM alongside the automatic 72-handler
split. The linked ARM9 uses 3,080,728 bytes and 30,696 bytes of ITCM.
The debug cartridge SHA-256 is
`540f2cb84ed7259c9341f35ceb7c9e1f9dd711f4325a047234ed6558e0d4ba3d`.
The reporting-only update after the timing build generated identical
C. Across the three new builds the generated 65C816 C and ARM7 ELF stayed
byte-identical.

Run `sh tools/host/work.sh '' '' flight` after the host comparison to
check retirement. The new build retired 50,810,625 Super FX instructions
in the flight window, as before. It entered the local dispatch switch
530,169 times including 202,500 outer lookups. The separate
[graphics probes](../tools/gpu/README.md#corneria-quality-and-speed-tradeoffs)
preserve these gameplay inputs.

ARM9 branches from the indexed dispatcher to a page fell from 268,921
in `clockbanks` to 202,500 in `clockjumps`. The final run took 34.842
ms per guest tick against a target of 16.639. Generated pages consumed
5.961 ms, GSU runtime and helpers 5.797, CPU and GSU scheduling 5.175,
and the polygon callback another 0.894. The 1.736 ms of pixel-write
work overlaps the helper numbers. Card reads cost 0.026 ms. The
instruction cache missed 13,946 times per flight tick overall,
down from 14,504 in `clockvectors`.

The final flight completed at 7.18 pictures/s against 15.02 originally.
The three 75-picture groups took 10.871, 10.026 and 10.460 seconds.
All 901 aligned samples and 225 update intervals agreed with the
reference. The 226 distinct screen hashes agreed with `clockvectors`
in order. The ARM9 watches, input checks and fault checks matched the
extended host replay through guest tick 10,135.

The no-input opening still fails strict original timing. It preserves
1,017 ordered VRAM updates, with 359 of 407 phase intervals matching.
There were 410 visible changes in the latest opening. Comparing the
unshifted display slices against `clockvectors` gives one extra hash at
the end. The 410 hashes two scans inside the boundaries match in order.
The seven sampled audio counters match `clockbanks`. These checks do
not establish sound quality, later gameplay or physical DS speed.

### Batched pixel writes and fast memory

Use `make debug CLOCKS=1 CLIP_HEIGHT=1` and the
[clocked replay](../tools/cadence/README.md#clocked-replay). These measurements
use the same single-screen 4 MiB melonDS interpreter with timed cache and
JIT off. The cartridge renders to emulated RAM. The separate
[ten GPU methods](../tools/gpu/README.md#corneria-quality-and-speed-tradeoffs)
measure submission cost and visual differences in a display-capture probe.

| Build | Opening s | Flyover s | Title s | Flight s | Flight pictures/s | Free heap bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Original | 29.302 | 11.847 | 2.063 | 14.975 | 15.02 | — |
| Previous split, `clockjumps` | 44.702 | 18.517 | 2.762 | 31.358 | 7.18 | 93,732 |
| Batched drawing, unsplit, `clockrows` | 44.424 | 17.861 | 2.762 | 32.126 | 7.00 | 71,788 |
| Batched drawing, automatic split, `clockrowfit` | 42.891 | 17.406 | 2.498 | 30.655 | 7.34 | 93,764 |

The existing polygon callback now passes consecutive rows to the
portable `sr_gsu_plot_rows` helper after its budget and bounds checks.
No new guest PC or manual placement is required. In the 4bpp background
path, two following nonempty rows retire all previous pending pixels.
The helper writes this prefix directly and reconstructs the two queued
blocks through the ordinary tail. Other configurations still work one
span at a time. The two batched builds also avoid a redundant checkpoint
owner check and update the interrupt return PC only on paths that can
suspend or interrupt the guest.

The first trial added the 1,260-byte writer to the shared Super FX fast
memory list. The initial link exceeded the reserve. The previous planner
evicted a call helper and disabled the entire split. In flight, the
compact executor grew from 2.799 to 3.799 modeled ms/tick, despite the
improvement in drawing. The revised `fit` accounts for that excess when
swapping out the scanout driver. It accepts the measured primary only if
all displaced helpers can return and the reserve still fits. Here the
8,504-byte primary fit in 9,080 available bytes. It retained the same 72
handlers covering 49,314 of 58,439 static uses. The generated CPU and
Super FX C and ARM7 ELF match `clockjumps` byte for byte. The final
ARM9 uses 3,081,936 bytes with 31,936 bytes in ITCM. Debug SHA-256 is
`28ccf640c327d9d146593b03f9e76dbb51beb16af299410bdf61a837cc5ce437`.

In flight, 143,263 single-row calls from the polygon callback became
13,850 batches. The batches delegated 26,623 rows to the span helper.
The original compiled loops still made 36,647 span calls. The game
retired 50,810,625 Super FX instructions as before. Pixel writers
fell from 1.736 to 1.165 modeled ms per tick. The whole tick went from
34.842 to 34.061 ms. The target is 16.639 ms. Exclusive costs for this run
include 5.980 ms in generated GSU pages, 5.243 ms in GSU helpers
(including pixel writers), 5.141 ms in scheduling, 2.792 ms in the
compact CPU executor and 0.808 ms in the polygon callback. The number of
instruction misses per tick moved from 13,946 to 13,925. Card reads
cost 0.027 ms. These are individual runs sensitive to code placement.

The three groups of 75 flight pictures took 10.658, 9.837 and 10.160
seconds. All 901 aligned host samples and 225 intervals matched the
original. The 226 ordered DS display hashes matched `clockjumps`.
For the extended check, run `SF_EXTENDED_LOG=1 sh tools/host/corneria.sh 10400`
and compare the extended log with the guest CSV via `tools/cadence/flight.awk`.
The ARM9 watches, input and fault checks matched through tick 10,371.
Unaligned phase and GSU RAM observations still match only 879 and 351
of the 901 samples respectively.

The no-input opening preserves 1,017 ordered VRAM updates. Strict
timing still fails at 359/407 phase and 968/1,016 VRAM intervals.
The unshifted DS window has 409 changes, one fewer at the end than
`clockjumps`. Shifting both boundaries one scan gives identical ordered
hashes with 410 changes. The first 54 guest ticks including audio load
took 18.581 seconds and are excluded. The ARM7 queue peak rose from 23
to 33. The six other sampled counters matched, including zero stalls.
Waveform quality, physical DS speed and later gameplay remain unverified.

### Scheduling and register transfers across regions

These measurements use the [clocked replay](../tools/cadence/README.md#clocked-replay)
with timed ARM9 caches, JIT off, one screen and 4 MiB of main memory.
The benchmark cartridge still renders into guest RAM on the CPU.
The runs retain the same existing polygon hook, the 72-handler
`fit` split and ARM7 audio. No game addresses or replay frequencies
were supplied to the new compiler passes.

| Build | Opening s | Flyover s | Title s | Flight s | Flight pictures/s | Free heap bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Original | 29.302 | 11.847 | 2.063 | 14.975 | 15.02 | — |
| Previous control, `clockrowfit` | 42.891 | 17.406 | 2.498 | 30.655 | 7.34 | 93,764 |
| Paged ROM bank map, `clockmap` | 42.756 | 17.289 | 2.364 | 30.456 | 7.39 | 93,028 |
| Plus timing continuations, `clockspan` | 42.422 | 17.189 | 2.180 | 30.321 | 7.42 | 87,908 |
| Plus grouped pages, `clockclusters` | 42.313 | 17.205 | 2.180 | 30.171 | 7.46 | 102,660 |
| Plus register forwarding, `clockedge` | 42.192 | 17.155 | 2.163 | 30.104 | 7.47 | 97,764 |

The rows are ordered by feature set. The grouped build was measured
before the timing-only control. Each row represents a single linked
layout. Small differences can include changes in instruction placement.
The flyover is part of the opening. These windows exclude initial audio
loading. The flight compares the same 225 changes over 900 guest ticks
after entry into Corneria. The scored interval starts at host tick 4951
and ends at 5851, corresponding to ticks 6000 through 6900 in the
original-speed reference.

To repeat the last three builds, use one command at a time in this
project root and run the linked replay instructions before replacing
the cartridge. Save the profile and sorted symbols for each run.
The first control predates the new pager binding. The second has the
binding and predates the new timing index.

```sh
SF_CLOCK_REPORT=build/measure/clocks.json make debug CLOCKS=1 CLIP_HEIGHT=1
SF_CLOCK_REPORT=build/measure/clocks.json make debug CLOCKS=1 CLIP_HEIGHT=1 GSU_CLUSTERS=1
SF_CLOCK_REPORT=build/measure/clocks.json make debug CLOCKS=1 CLIP_HEIGHT=1 GSU_CLUSTERS=1 GSU_EDGE_LOCALS=1
```

For the instruction counts, use `sh tools/host/work.sh '' '' flight`.
The instrumented host compares its guest log with the uninstrumented
run before reporting. For the modeled costs, use `PROFILE=1` and
`-v architecture=1` in the [cost report](../tools/cadence/README.md#clocked-replay).
The table below combines both phases. The final column is included
in the page cost. Times are milliseconds per guest tick.

| Flight build | ARM9 steps/tick | ROM latch helpers | Checkpoint + estimator | Indexed dispatch | Generated pages | Page I-fill |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `clockrowfit` | 917,835 | 0.824 | 3.957 | 0.258 | 5.980 | 3.256 |
| `clockmap` | 905,294 | 0.629 | 3.935 | 0.248 | 5.942 | 3.206 |
| `clockspan` | 895,136 | 0.629 | 3.726 | 0.248 | 5.940 | 3.207 |
| `clockclusters` | 892,895 | 0.629 | 3.780 | 0.209 | 5.918 | 3.234 |
| `clockedge` | 892,812 | 0.635 | 3.725 | 0.211 | 5.857 | 3.168 |

**ROM reads.** The shared DS attachment builds 96 bank descriptors
once, using 388 bytes including the size. The compiler runtime uses
the original physical pager with those offsets and masks. No cache
slot pointer survives a read. The host pager check matched all 6,010
ticks and input markers with 24 loads of 4 KiB in the flight window.
It serviced 938,050 byte requests and 213,551 word requests. Run
`sh tools/host/pager.sh 4 168` after the Corneria host check.

**CPU time.** The generated `sr_clock_try_span` follows indexed timing
rows within a single observed CPU span. It still retires the previous
charge at the same checkpoint and retries the full estimator on a miss.
The 5 KiB index reduced execution by 10,189 ARM9 steps per tick in
the two timing functions and increased reads by 1,426 per tick.
The host work probe counted 879,480 CPU checkpoints during flight,
including 381,113 with the Super FX running. Combining lookups leaves these synchronization
boundaries in place.

**Graph structure.** A branch into another 1 KiB slot used to
return to dispatch. The graph pass paired eight sets of
slots, reducing the number of C page functions from 25 to 17. It kept
the 384-slot physical index and increased static direct links from
2,038 to 2,100. The generated page symbols shrank from 534,108 to
519,336 bytes. Page visits fell from 202,500 to 164,630 and dispatch
visits from 530,169 to 497,660. Instruction fills inside generated pages
still took 3.234 ms per tick. Static size and entry counts alone would
overstate the benefit.

**Register forwarding.** The graph identified 912 final register writes
eligible for direct transfer across 745 links, compared with 892 and 726
without grouping. R0 through R11 can stay in locals on a proved edge
when the receiving block will redefine the value before any observer.
Control transfers can use the incoming value before the delay slot
changes it. A short grant or different destination commits the live
values. There is a single body per region. In flight, local write events
rose from 5,827,973 to 6,831,215. The only changes in the host work
census were 1,003,242 additional local events. All 50,810,625 guest
instructions still retired. The page functions grew by 4,908 bytes. The
actual linked code issued 457 fewer reads and 1,036 fewer stores per
guest tick within those functions. Steps at sites with memory traffic
fell by 1,381 after subtracting skipped conditions. Steps at other sites
rose by 1,083 and skipped conditions rose by 282. The net change was
only 16 fewer ARM9 steps per tick in the pages. The difference in total
flight elapsed time was 0.074 ms per tick, too small for a confident
speed claim across layouts.

**Validation.** The live CPU decoder agreed on 9,516,025 estimates and
36,668,801 guest operations. The timing model labels 11,657 estimates
uncertain. Agreement with the decoder checks the implementation of
that model. The independent IRQ and grant runs matched for 6,010 ticks.
The separate span and polygon controls each matched all 2,400 reports.
The host matches all 901 aligned flight samples for GAMEFRAME, VRAM,
CGRAM and the page pair, and all 225 update intervals. Unaligned phase
and Super FX RAM counts remain 879 and 351 out of 901.
All 226 ordered top-screen hashes matched the grouped build. The
extended ARM9 watches matched through tick 10,440. Three consecutive
sets of 75 flight updates took 10.404, 9.788 and 9.912 seconds. The
first 54 ticks before the scored opening took 18.854 seconds. The four
new builds returned identical audio counters including 161 live writes,
peak queue depth 34 and zero ring stalls.

The opening still fails strict timing with 359 of 407 phase intervals
and 968 of 1,016 VRAM intervals correct despite all 1,017 VRAM updates
matching in order. The translator still emits 77 indirect guard sites.
These runs do not establish audio fidelity, late-game coverage or
physical DS timing.

**Remaining cost.** The last run took 33.449 ms per tick against the
16.639 ms target. Scheduling consumed 4.890 modeled ms inside the game
update, including the active checkpoint. The page functions spent 3.168
of their 5.857 ms on instruction fills. Another 5.584 modeled ms were
outside the game update. Even the [optimistic 3D estimate](../tools/gpu/README.md#register-forwarding-flight-estimate)
for replacing all named drawing work with flat triangles covers about
13% of the remaining gap. These measurements support keeping the new
graph features available independently while testing a larger change.

**Next compiler boundary.** Carry CPU timing and observable side effects
through native and packed lowering together. A merged span needs a
proved deadline bound, the correct M/X and D/DB penalties, and an
ordinary entry for a short budget. Preserve guest-visible order at
polls, bus ownership changes, DMA, interrupts and hooks. Validate on
the same guest timeline and measure both the executed instructions
and the cost of fetching them.

| Debug build | SHA-256 |
| --- | --- |
| `clockmap` | `aebfe01e7765bac5adef05edd716ba91cb89bdeefa6d30a07fee8e295580b97b` |
| `clockspan` | `b28a0fae6ee56502270a71822117adb5695fb984ce9b7006c4879978bcd81840` |
| `clockclusters` | `2bfe1132591dee063bae68edf8c4723966433743b81b9b741eebf0cb25605ee6` |
| `clockedge` | `9439c2ab793cfc38054ce71bf31cd3f38e7c47dafff2c27b9c5008f51f675f2e` |

### Timed loops and Super FX operations

These are single-run comparisons on the [same interpreter route](../tools/cadence/README.md#clocked-replay)
as `clockedge`, with timed ARM9 caches, stock 4 MiB, one screen and the
existing polygon callback. Every row uses the generated timing table,
the same 72 primary packed CPU handlers selected by `fit` and ARM7 audio.
The flight measures 225 changes between ticks 4,951 and 5,851. It
excludes audio loading, menus and approach. The flyover is a subset
of the opening. Small deltas can include placement and refresh effects.

| Change | Opening s | Flyover s | Title s | Flight s | Flight ms/guest tick | Free heap bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Original speed | 29.302 | 11.847 | 2.063 | 14.975 | 16.639 | — |
| Register forwarding control, `clockedge` | 42.192 | 17.155 | 2.163 | 30.104 | 33.449 | 97,764 |
| Cached deadline and adjusted costs, `clockbudget` | 42.070 | 17.066 | 2.164 | 30.304 | 33.672 | 97,156 |
| Plus counted CPU loops, `clocklaps` | 41.955 | 17.033 | 2.080 | 30.555 | 33.950 | 74,820 |
| Plus shared ITCM estimator, `clockprice` | 41.771 | 16.966 | 2.081 | 30.121 | 33.467 | 91,780 |
| Separate loop functions on `clockprice`, `clockcycles` | 41.872 | 17.016 | 2.081 | 30.304 | 33.672 | 90,948 |
| Paired branches and mask walks on `clockprice`, `clockkernels` | 41.390 | 16.732 | 2.081 | 29.870 | 33.189 | 99,300 |

The final two experiments independently extend `clockprice`. Use the
following command for the control, then add `GSU_CYCLES=1` for the
layout trial or `GSU_BRANCHES=1 GSU_MASKS=1` for the combined trial.
Run and save the replay checks before changing the build. The first
two trials predate the shared estimator.

```sh
SF_CLOCK_REPORT=build/measure/clocks.json make debug CLOCKS=1 CLOCK_LOOPS=1 CLIP_HEIGHT=1 GSU_CLUSTERS=1 GSU_EDGE_LOCALS=1
```

**CPU scheduler.** A deadline bounds the number of clocks that can be
charged before a possible device, interrupt or frame boundary. A fixed
WRAM loop can reserve only complete iterations strictly inside this
window. Its first charge settles the incoming block and the final
executed head remains pending. Any short remainder resumes normally.
An observer, live device transition or unproved path can refuse the
entire request before guest state changes.

On `clockprice`, `sh tools/host/clock-loops.sh` matched all 6,010 host
reports with reservations enabled and forcibly declined. In the scored
window 985 batches covered 41,270 iterations. Twenty stopped early.
All executed opportunities used one head per lap, 4.69% of the 879,480
unbatched CPU entries. Multi-head support was exercised synthetically.
The live decoder agreed at 9,516,025 checkpoints and marked 11,657
uncertain. The two estimators share assumptions, so this checks
implementation consistency rather than exact SNES bus timing.

Adding a second lookup caller in `clocklaps` caused ARM GCC to move
the 532-byte table walk out of instruction TCM and retain a 16 KiB
instruction-count table. Using one shared time-only caller restored
fast placement and eliminated that table. The timing routines
including any outlined lookup fell from 4.054 to 3.610 modeled ms
per flight tick. These totals include the loop reservation function.
Overall ARM9 steps fell from 886,818 to 883,480. This recovered the
regression within the experiment. The earlier `clockedge` flight is
still close enough that a net flight gain here is unproven.

**Super FX layout.** The compiler isolated 52 closed groups containing
1,196 primary regions. A direct edge can carry unpublished register or
flag state, so a group includes connected feeders and exits. Original
dispatch pages retain hooks, short grants and scalar restarts. No extra
dispatch occurs between loop iterations. In the flight profile the
linked functions containing primary loops executed 59,976 ARM steps
per tick. Looking at all page functions together, instruction misses
rose from 5,568 to 5,795 per tick. ARM steps rose from 112,440 to
115,497 and the modeled time from 5.838 to 6.104 ms. The simpler
layout remains the comparison point.

**Super FX operations.** The compiler paired 337 conditional transfer
sites and recognized two mask walks. The host work census observed
31,206 mask batches at one of those two heads, accounting for
1,153,148 of 50,810,625 guest instructions in the flight window.
They replaced 398,982 ordinary region visits. Returning at the end of
a batch added 31,205 dispatches, with the same 164,630 page visits.
Each pixel still goes through the shared plotter, including dither,
clipping and the pending pixel queue. No ROM address is part of the
recognizer. The combined timing does not isolate the contribution
of each pass.

**Which requests behave like DSP-1 commands?** The [request counter](../tools/host/CORNERIA.md#super-fx-requests-and-timing)
records the first grant through STOP and cross-checks every entry
against the work rows. Addresses below label observations only.

| Window | Complete launches | Single grant | Synchronous only | Crossed a guest tick | Main render instructions / all |
| --- | ---: | ---: | ---: | ---: | ---: |
| Opening | 4,851 | 3,996 | 4,443 | 408 | 92,142,866 / 104,691,673 |
| Corneria | 3,825 | 3,326 | 3,600 | 225 | 41,467,070 / 50,810,625 |

In flight three entry points always fit in one grant. Together they
accounted for 2,605 launches and 493,574 instructions, under 1% of
guest work. The renderer at `$01:AC1D` accounted for 81.6%
of guest instructions. All 225 launches spanned ticks. They retired
13,803,590 instructions before the CPU reached its wait and 27,663,480
during deferred polling. Treating the entire launch as an immediate
math function could expose future RAM or IRQ state to the CPU.
A useful DSP-1-style replacement here is a proven sub-operation with
an exact charge and ordinary resumable entries. Instruction fractions
are not estimates of ARM9 time saved.

**ARM7 capacity.** A separate watch-only flight pass on `clocklaps`
matched the usual timestamps and CPU counters at all 901 boundaries.
The audio pump averaged 11.994 ms per guest tick. Mixing averaged
1.101 ms and can interrupt the pump. The largest four-tick pump average
was 15.382 ms. Keeping pump cost per tick and mixer cost per elapsed
second constant would leave about 4.1 ms on average at original speed,
before other services. This is a model, with little room for bursts.
A separate hardware probe measured a median 39.4 µs per empty serial
observation with local queue checks. One round trip per short 370-op
grant would alone cost about 1.62 ms per guest tick at the observed
36,939 grants in flight. A real job protocol could differ. No Super FX
work moved to ARM7.

To repeat that diagnostic, use the flight runner on the same cartridge,
substituting the six 32-bit shared audio fields for the game-specific
watches on a separate pass. Resolve the shared base for the current
link first. The measured layout used `0x0233e000` and offsets `0x30`,
`0x48`, `0x04`, `0x20`, `0x28` and `0x00` for pump ticks, mixer ticks,
write cursor, read cursor, SPC cycles low and magic. Divide counter
deltas by 523,655.97 ticks/s, and compare with elapsed ARM9 timestamps
at 67,027,964 ticks/s. This pass cannot replace the ordinary game
watches or the reference checks.

**Time budget.** The combined trial reduced ARM9 instructions in the
generated Super FX pages from 112,440 to 109,160 per flight tick and
page instruction misses from 5,568 to 5,241. Page time fell from
5.838 to 5.607 ms. Across the entire profile the step count went
from 883,480 to 877,664. Measured flight time fell by 0.251 seconds
over 225 pictures. The three groups of 75 took 10.315, 9.726 and
9.828 seconds. All 226 ordered flight display hashes match the control
and the ARM9 watches matched the extended host through tick 10,544.

The [budget report](../tools/cadence/README.md#screening-a-speedup)
holds all other work fixed. The numbers below use the combined build.
Each row is a separate estimate. Modeled costs depend on the emulator
and can change with the code layout.

| Scope in flight | Cost ms/tick | Elapsed if twice as fast | Elapsed if free |
| --- | ---: | ---: | ---: |
| Super FX pages, runtime and polygon callback | 11.525 | 27.426 | 21.663 |
| CPU bodies, compact executor and dispatch | 5.892 | 30.243 | 27.296 |
| Scheduling | 4.881 | 30.748 | 28.308 |
| All three groups above | 22.299 | 22.039 | 10.890 |
| Outside the game update | 5.613 | 30.382 | 27.576 |

The 16.639 ms flight target would require a 3.88× speedup across those
three groups if other costs held steady. In the opening the same
calculation gives 1.97×. The 1.282 ms/tick difference between modeled
and elapsed flight time has no assignment here. The outside cost
includes scanout, preparation and other work, so it cannot all be
credited to video. A change to scheduling can also affect cache
interference and interrupt timing. These are feasibility estimates,
not predictions or hardware measurements.

**Cost by Super FX launch.** The [ordered grant comparison](../tools/cadence/README.md#matching-super-fx-calls-to-arm9-time)
used the unchanged `clockkernels` cartridge with the stock 4 MiB timed
interpreter. Its guest records, display CSVs and all five original
profiler tables reproduced byte for byte in both scenes. The opening
APU dump also matched. All 61,188 calls matched host grant order, tick,
entry, retired count and launch boundaries. This checks consistency
with the earlier run. The original-game differences below remain.

| Window | Calls | All calls ms/tick | Renderer before wait | Renderer during wait | Other launches |
| --- | ---: | ---: | ---: | ---: | ---: |
| Opening | 18,389 | 9.526 | 0.165 | 8.981 | 0.380 |
| Corneria | 42,799 | 11.989 | 4.339 | 6.603 | 1.047 |

The modeled ARM9 costs include callees of `sr_gsu_step` and omit interrupt
handler instructions. They overlap the symbol totals and differ in scope.
The three flight entry points that always finish in one grant together
cost 0.232 ms/tick. The renderer at `$01:AC1D` accounts for 91.3% of
step time in flight and 96.0% in the opening. Even removing all its
flight work at fixed other costs leaves 22.25 ms/tick against 16.64 ms.

In flight the renderer averaged 373 instructions across 37,002 grants
before the first poll and 14,446 across 1,915 deferred poll grants.
Those phases cost 18.96 and 14.40 modeled ARM9 cycles per guest
instruction. Instruction and read fills contributed 8.77 and 4.85
cycles. The ordering reverses in the opening (6.93 and 11.84 cycles).
Work differs sharply. In the opening 2,025,447 of the 2,801,270 early
instructions were accelerated fills. In flight the polygon callback
covered 232,411 instructions before the wait and 9,308,025 during it.
The difference between averages cannot establish a batching speedup.

**Identical work with shorter slices.** The [host replay check](../tools/cadence/README.md#checking-shorter-super-fx-slices)
passed with limits of 370 and 1 on every original call. Each pass
compared 104,691,673 opening and 50,810,625 flight instructions at the
original return boundaries. The table measures execution paths in the
host test with the same generated code. The cartridge was unchanged.

| Flight work | Original grants | Maximum 370 per step |
| --- | ---: | ---: |
| Calls to the step function | 42,799 | 140,307 |
| Dispatches | 528,865 | 1,125,942 |
| Scalar instructions | 200,196 | 640,661 |
| Guest instructions covered by polygon callback | 9,540,436 | 1,278,247 |

A smaller budget can force the same work off a fast path. Test
resumable generated regions that execute useful prefixes under a short
budget and publish exact state at each deadline. Extending a grant
across CPU-visible memory or IRQ boundaries would change the schedule.
Use a matched ARM9 run to measure any speedup.

**Verification and limits.** The combined trial left 99,300 bytes of
free heap with 32,128 bytes of instruction TCM used. The first 2,400
intro and 6,010 Corneria host reports matched the controls. Extended
host reports matched the prior record through tick 9,780. The independent
decoder check matched all 9,516,025 recorded checkpoints. The same
77 indirect sites remain guarded. The existing pager probe still
measured 24 loads of 4 KiB in the flight window.

All 901 aligned flight samples matched the original for GAMEFRAME,
VRAM, CGRAM and the page pair, including all 225 update intervals.
Raw phase and Super FX RAM comparisons without alignment still match
only 879 and 351 samples respectively. The opening still matched all
1,017 ordered VRAM samples but only 968 of 1,016 intervals, and
359 of 407 phase intervals. The strict intro check fails. The ordered
DS display sequences in the opening, flyover and title match the
control with 411, 145 and 42 distinct hashes. The title window still
includes a black scan. The seven sampled ARM7 counters match
`clockprice`, including a queue peak of 43 and no recorded stalls.
These checks do not establish waveform quality, later gameplay or
performance on a physical DS.

| Debug build | SHA-256 |
| --- | --- |
| `clockbudget` | `17a77cda38a060856e8fa5bf3e3982488d1309c38f3803217dbb73d682e21871` |
| `clocklaps` | `6e9761177b4b2be10919352a10d3291332d6a6ed71dad23abc1eee9f202fcc17` |
| `clockprice` | `461b3f6e7e161aa1d4de5cc28b2f0b7d7a7de0c67d549035a5f431d2e6ac7360` |
| `clockcycles` | `118595e43df24b9462dbec35a33419805448375f0b982c11a3216ce0e4ac59ed` |
| `clockkernels` | `d28543b5c0da6d64e01fcf197a83a1d4cb6132bd22bdfe381773c6d460356dce` |

### Region layout and scanout trial

The first `clocklayout` build improved the Corneria time by 0.752 s
and slowed the opening by 0.67 s. **Both strict checks failed.** The
largest modeled difference in each scene was in scanout. Time inside
the game update changed by less than 0.06 ms per guest tick. Keep
`clockkernels` as the comparison point.

This trial added 256-byte Super FX placement groups, guarded returns,
native MERGE, resumable fills, mask continuations and an optional
stable HDMA span path. Run the [clocked replay](../tools/cadence/README.md#clocked-replay)
from StarFoxDS with this debug command, then collect the
[grant profiles](../tools/cadence/README.md#matching-super-fx-calls-to-arm9-time)
and [dispatch counts](../tools/cadence/README.md#counting-super-fx-dispatches).
Keep the original eight Start pulses in the flight probe and no input
during the opening.

```sh
SF_CLOCK_REPORT=build/measure/clocks.json make debug CLOCKS=1 CLOCK_LOOPS=1 \
  GSU_LAYOUT=1 HDMA_STABLE=1 GSU_MASKS=1 GSU_BRANCHES=1 CLIP_HEIGHT=1 \
  GSU_CLUSTERS=1 GSU_EDGE_LOCALS=1
```

The measured debug image had SHA-256
`b9da526bc064291785d0534db0481388b753b79d921aa142e45112e8d7172a1d`.
The compiler counted 139 candidate transfers between functions before
grouping and 99 after. It added 52 guarded return links. A later static
report with weighted branch ranking and computed continuation entries
counted 95 remaining transfers. That report has no timing in this trial.
Check the image hash and the generated report before comparing runs.

The first 79-handler CPU split required 9,104 bytes against an 8,844-byte
budget. The smaller retry passed at 75 handlers and 8,744 bytes, covering
49,725 of 58,439 static uses. The final link used 32,416 bytes of ITCM and
left 75,204 bytes of heap. The pager still loaded 24 pages of 4 KiB in
the flight window.

| Scene | Reference s | `clockkernels` s | `clocklayout` s | Speed vs reference |
| --- | ---: | ---: | ---: | ---: |
| Opening | 29.302 | 41.390 | 42.062 | 69.66% |
| Flyover within opening | 11.847 | 16.732 | 17.088 | 69.33% |
| Title | 2.063 | 2.081 | 2.064 | 99.94% |
| Corneria | 14.975 | 29.870 | 29.118 | 51.43% |

These are single runs of the stock 4 MiB timed melonDS interpreter.
The 18.550 s before the scored opening includes audio loading. The
flight excludes the 214.482 s before tick 4,951. The next 225 updates
averaged 7.73 per second. The three 75-update groups took 10.110, 9.480
and 9.528 s.

| Scene and build | Elapsed ms/tick | Modeled in `RtlRunFrame` | Modeled outside | Of which `run_ppu_scanout` |
| --- | ---: | ---: | ---: | ---: |
| Opening `clockkernels` | 23.557 | 16.603 | 5.509 | 1.426 |
| Opening `clocklayout` | 23.940 | 16.550 | 5.968 | 1.835 |
| Corneria `clockkernels` | 33.189 | 26.294 | 5.613 | 1.423 |
| Corneria `clocklayout` | 32.353 | 26.280 | 4.562 | 0.493 |

Scanout is a subset of outside time. Modeled costs leave 1.512 ms/tick
of the trial's elapsed flight time unassigned. The generated Super FX
pages alone went from 5.607 to 5.612 modeled ms/tick in flight despite
2,435 fewer ARM9 steps per tick. Instruction misses there rose from
5,241 to 5,306 per tick. The simultaneous changes to placement, HDMA
and the CPU split prevent attributing the gain to any one pass.
The timed runner also changed between the two profiles. Its SHA-256
prefix changed from `0e2cbd679a62` to `4c878177689b` with IRQ reentry
and ITCM watch guards. The [earlier spot check](../tools/cadence/README.md#matching-super-fx-calls-to-arm9-time)
covers only part of the opening.

**Observed work.** Each row counts the same guest instructions on the
host as the corresponding control. The one-instruction replay matched
the device state and RAM at all 18,389 opening and 42,799 flight grant
boundaries. The ordered ARM9 profiles matched the host grant logs.

| Scene and build | Dispatches | Page entries | Scalar instructions |
| --- | ---: | ---: | ---: |
| Opening `clockkernels` | 528,322 | 188,748 | 116,562 |
| Opening `clocklayout` | 440,772 | 157,756 | 91,458 |
| Corneria `clockkernels` | 528,865 | 164,630 | 200,196 |
| Corneria `clocklayout` | 450,939 | 164,314 | 168,133 |

Of the trial's 450,939 flight dispatches, 42,799 opened a grant,
121,515 crossed between page functions and 286,625 restarted locally.
The four busiest source and target pairs accounted for 71,448 crossings
(58.8%). The trial removed 77,926 dispatches yet just 316 page entries
in flight. The static counts have no frequency information.

**Checks and limits.** The 2,400 opening and 6,010 flight host reports
matched the controls. Extended host reports matched through tick 9,780.
The ARM9 watches agreed with the host through tick 10,800 and the
fault checks passed through tick 10,926. All 901 aligned flight samples
matched the original for GAMEFRAME, VRAM, CGRAM and page pair, including
all 225 update intervals. Unaligned phase and Super FX RAM comparisons
matched 879 and 351 samples. The opening still matched 1,017 ordered
VRAM samples but just 968 of 1,016 intervals and 359 of 407 phase
intervals.

The strict flight display window had 224 changes and 225 distinct top
screen hashes, one short of each requirement. Moving both windows by
one scan reproduced all 226 ordered hashes from `clockkernels`.
The unshifted opening and flyover likewise ended one hash short
(410 and 144 distinct). Shifting both windows by two scans matched the
410 ordered opening hashes, and shifting by one matched the 145 flyover
hashes. The title matched all 42 unshifted hashes with one black scan.
These shifts diagnose the boundary difference and leave the original
scores and failures intact.

The sampled ARM7 counters matched the control at 1,019,259 packet
polls, 77,996 words, 2,503 chunks, 161 acknowledged live writes,
28,938 live reads, a ring peak of 43 and zero stalls. This checks
neither waveform fidelity nor timing on a physical DS.

### Composable math trial

The `clockmath` run exercised compiler-generated math on a stock 4 MiB
timed melonDS interpreter with JIT off. It kept the existing polygon
hook. Neither the timing data nor any game addresses select math sites.
Use the same [clocked replay](../tools/cadence/README.md#clocked-replay)
and [paired host checks](../tools/cadence/README.md#measuring-the-math-pass).

```sh
SF_CLOCK_REPORT=build/measure/clocks.json make debug CLOCKS=1 CLOCK_LOOPS=1 \
  GSU_LAYOUT=1 GSU_MATH=1 HDMA_STABLE=1 GSU_MASKS=1 GSU_BRANCHES=1 \
  CLIP_HEIGHT=1 GSU_CLUSTERS=1 GSU_EDGE_LOCALS=1
```

The measured debug image had SHA-256
`6ab05db97f99571c4625e353e2f7d015faeb4baeea4bc9e9cc3663b869c5397c`.
The final link used 32,416 bytes of ITCM and left 77,604 bytes of heap.
The 42-page ROM cache loaded 24 pages of 4 KiB during the flight window.

**Math alone.** With all other options held fixed, four rounds of
analysis found 202 products, 43 multiply-adds, 66 dot products including
subtotals and six groups of rows sharing inputs. These counts overlap.
The compiler extended five regions and combined two three-term Q15
sums and four scaled extractions. An independent ARM9 compile with
`-marm -Os` shrank the Super FX object from 588,115 to 586,803 bytes.
The disassembly with math enabled matched the measured build.

| Host counter | Opening off | Opening on | Corneria off | Corneria on |
| --- | ---: | ---: | ---: | ---: |
| Guest instructions | 104,691,673 | 104,691,673 | 50,810,625 | 50,810,625 |
| Region entries | 6,361,681 | 6,350,361 | 3,027,660 | 3,020,614 |
| Dispatches | 410,935 | 410,938 | 388,077 | 388,009 |
| Page entries | 160,547 | 160,547 | 114,287 | 114,291 |
| Combined Q15 sums | 0 | 2,442 | 0 | 1,800 |
| Combined extractions | 0 | 36,644 | 0 | 63,694 |

The host tick reports and ordered grant logs matched byte for byte
with math off and on. Replaying one instruction at a time matched
the board state and RAM at 18,389 opening and 42,799 flight grants.
The 65C816 algorithm report independently found four scaled extractions
and 16 affine expressions requiring a binary-mode check. Generating
the report left all 16 CPU C files identical.

**Combined DS timing.** This image also includes weighted placement
and computed continuation entries. The compiler counted 95 remaining
cross-group transfers against 99 in `clocklayout`. These single runs
cannot isolate the time saved by the math pass.

| Scene | Original s | `clocklayout` s | `clockmath` s | Speed vs original |
| --- | ---: | ---: | ---: | ---: |
| Opening | 29.302 | 42.062 | 41.721 | 70.23% |
| Flyover within opening | 11.847 | 17.088 | 16.815 | 70.45% |
| Title | 2.063 | 2.064 | 2.065 | 99.93% |
| Corneria | 14.975 | 29.118 | 28.633 | 52.30% |

The opening excluded 18.670 s before tick 54 including audio startup.
The flight excluded 214.334 s before tick 4,951. Three successive groups
of 75 updates took 9.978, 9.277 and 9.377 s. The 225 updates ran at 7.86
per second against the original 15.03. The gap is still 15.175 ms per
guest tick (31.814 vs 16.639). Generated Super FX pages accounted for
5.449 modeled ms/tick and CPU and Super FX scheduling for 4.966.
The standalone matrix request used 0.0354 ms/tick while the main
render request used 10.537. These request totals include other work
and overlap the page costs.

The per-launch host report attributes all 1,800 combined flight dots to
the standalone matrix launch and all 63,694 scaled extractions to the
main rendering launch. That distinction matters for further work.
The mapped transform, projection and facing cases in the generated
Super FX pages cost 0.308, 0.436 and 0.224 modeled ms/tick respectively.
The four extraction sites all feed signed byte multiplies. Any wider
combination must keep the wrap before extraction, preserve reused
subtotals and leave observed ROM reads in order. These cases alone
cannot cover a 15.175 ms shortfall. To inspect the evidence locally,
run the paired probe above and group the saved PC samples as follows.

```sh
awk -F, -f tools/gpu/geometry.awk build/measure/clockmath-flight-gsu.csv
```

**Validation.** All unshifted, ordered top-screen hashes matched
`clockkernels` in the measured opening, flyover, title and flight
windows (411, 145, 42 and 226). The 225 flight picture changes
passed without a scan adjustment. Host and ARM9 watches matched through
tick 10,800 and fault checks passed through 10,966. All 901 aligned
flight observations matched the original GAMEFRAME, VRAM, CGRAM and
page pair and all 225 update intervals matched. Raw phase and Super FX
RAM matches remained 879 and 351 out of 901.

**Opening timing still failed.** Ordered opening VRAM values matched
1,017 of 1,017, but only 968 of 1,016 VRAM intervals and 359 of 407
phase intervals matched the original. The opening times above are
diagnostic. The seven sampled ARM7 counters matched the previous run.
Audio waveforms and real hardware performance remain unverified.

### Signed byte reductions

The `clockbyte` trial used the same command, renderer, interpreter and
4 MiB memory limit as [the preceding trial](#composable-math-trial).
It extended `GSU_MATH=1` without adding a switch. The shared graph now
recognizes sums and differences of signed 8-bit products, wrapping
doubling, high-byte extraction and another multiply using that byte.
The Super FX backend combines single-use producers where the intermediate
flags and register values are dead. A shared subtotal can remain an input.
It preserves the order of subtraction and the 16-bit wrap before each
extraction. The 65C816 report remains analysis only.

| Scene | Original s | Prior math s | With signed reductions s | Combined expressions | Fewer temporary assignments |
| --- | ---: | ---: | ---: | ---: | ---: |
| Opening | 29.302 | 41.721 | 41.788 | 136,606 | 278,108 |
| Flyover within opening | 11.847 | 16.815 | 16.866 | — | — |
| Title | 2.063 | 2.065 | 2.065 | — | — |
| Corneria | 14.975 | 28.633 | 28.633 | 178,516 | 378,953 |

The last two columns count dynamic events in the host probe. To compare
the ARM work, run [the opcode report](../tools/cadence/README.md#measuring-the-math-pass)
for both saved profiles. The table covers only generated Super FX pages
inside the frame. Executed counts exclude failed ARM conditions.

| Window | Executed ARM instructions, both builds | SMULBB | SMLABB | MUL | Modeled ms/tick, both |
| --- | ---: | ---: | ---: | ---: | ---: |
| Opening | 151,922,116 | 363,063 | 77,633 | 3,286 | 4.154 |
| Corneria | 84,678,210 | 364,235 | 97,064 | 3,013 | 5.449 |

The generated C shrank by 1,572 bytes. An isolated `-marm -Os` compile
held text at 586,803 bytes. Some register assignments and instruction
ordering differed. Every measured opcode count matched. Corneria's
modeled page cycles also matched exactly. All its multiply and
multiply-accumulate instructions together accounted for 702,013 cycles,
or 0.012 ms/tick, excluding operand preparation. No speedup was measured.
Keep the pattern for composition with larger regions. Use the machine
counts to check whether future changes actually remove work.

The image SHA-256 was
`3569d2394f5ed6abe4fc99a6f59a9381e78ec0fd25e42bc4944ecaaf58c72d02`.
The ARM7 ELF, 16 CPU C files and linked symbol map matched the control.
Ordered grant logs and dispatch edges matched. The single-step checks
passed at all 18,389 opening and 42,799 flight grants. Unshifted
top-screen hash sequences matched the control (411, 145, 42 and 226
pictures), as did the seven sampled audio counters. The extended
flight matched host watches through tick 10,800 with no reported
fault through tick 10,966.

All 901 aligned flight observations and 225 update intervals matched
the original on the same checks as before. Raw phase and Super FX RAM
matches remained 879 and 351. Corneria ran at 7.86 updates/s against
15.03, leaving 15.175 ms/tick to recover. The opening still failed the
original timing check with 968/1,016 VRAM and 359/407 phase intervals
matching. Opening times remain diagnostic. The runs excluded the same
startup windows. Neither audio waveforms nor physical DS performance
were verified.

### Guarded memory loops

`GSU_GUARDED=1` opts into the compiler's guarded loop experiment.
It combines loads, arithmetic, stores and tests across direct blocks.
The usual credit and loop target checks still apply. Conditional exits
run their delay slot, publish live state and charge the executed prefix.
A resident ROM peek can supply sequential input without fetching pages.
The compiler selects four paths containing 101 instructions. Two ran
on both routes. Corneria executed 67,447 RAM iterations and 56,345
iterations with sequential ROM input.

```sh
SF_CLOCK_REPORT=build/measure/clocks.json make debug CLOCKS=1 CLOCK_LOOPS=1 \
  GSU_LAYOUT=1 GSU_MATH=1 GSU_GUARDED=1 HDMA_STABLE=1 GSU_MASKS=1 \
  GSU_BRANCHES=1 CLIP_HEIGHT=1 GSU_CLUSTERS=1 GSU_EDGE_LOCALS=1
```

The [paired checks](../tools/cadence/README.md#measuring-guarded-loops)
use the signed byte build as the control. These are separate timed runs
in the stock 4 MiB interpreter with the same CPU C, ARM7 ELF, existing
polygon hook and runner. The startup transfer is excluded. Opening
numbers remain diagnostic because only 968/1,016 VRAM and 359/407 phase
intervals agreed with the original.

| Run | Opening s | Flyover s | Title s | Corneria s | Generated page instructions executed in flight |
| --- | ---: | ---: | ---: | ---: | ---: |
| Signed byte control (`clockbyte`) | 41.788 | 16.866 | 2.065 | 28.633 | 84,678,210 |
| Initial guarded version (`clockguard`) | 42.483 | 17.338 | 2.064 | 29.151 | 84,951,415 |
| Direct exits and local RAM latch (`clocklap`) | 42.483 | 17.338 | 2.064 | 29.185 | 84,032,340 |

Direct exits restored all control dispatch counts (410,938 opening and
388,009 flight). The revised build executed 0.76% fewer instructions in
generated Super FX pages during flight, but page instruction refill time
rose from 2.934 to 3.109 ms/tick. Total page time rose from 5.449 to
5.660 ms/tick. The RAM loop head and latch fell from 0.090 to 0.064
ms/tick. The ROM loop pair rose from 0.159 to 0.229 ms/tick, before
separate ROM span and pager costs. These case estimates can shift with
code layout. The actual 42 × 4 KiB pager served all 16,964 peek requests
from resident pages and loaded 24 pages in the window. The option stays
off. The final image used 32,416 bytes of ITCM and left 74,948 bytes
of heap. Its SHA-256 was
`e7636caa583815569a30d094abcf07ee19e87da1bbbb68762683d49504a91fbd`.

The two routes matched the control on tick reports, ordered grants,
dispatch edges and seven sampled audio counters. Single-step comparisons
passed at all 18,389 opening and 42,799 flight grants. All 901 aligned
flight observations and 225 picture intervals agreed with the original
on the host. Raw phase and Super FX RAM matches were 879 and 351.
ARM9 watches agreed through tick 10,800 and no fault was reported through
10,876. The strict LCD window had 224 changes and zero black scans.
The final picture arrived on scan 14,799, one scan beyond the boundary.
Shifting both windows one scan gave the same 226 ordered hashes as the
control. The opening and flyover also differed by one trailing picture
at the unshifted boundary. These diagnostics leave the strict check in
place. Audio waveforms and physical DS performance remain unverified.

See [earlier rendering handoffs](../tools/gpu/README.md#moving-the-handoff-before-projection)
for the estimated effect of moving whole geometry stages to the GPU.

### Graphics interception

The host census through tick 1,444 counted 5,369,827 PLOT operations and
6,830 RPIX reads. Of the writes, 5,231,430 were at `$01:A75D`, the delay
slot of LOOP at `$01:A75C`. The shared compiler identified 12 candidate
loops in this image. It verifies the live branch target and available
budget before batching pixel pairs. A hook at either instruction keeps
the pair scalar. The compiler has no knowledge of this game's addresses.

The [game-specific walker](../port/polygon.h) intercepts the flat drawing
path at `$01:A681`, after clipping and projection. R0+2 gives the count.
X and Y occupy successive little-endian words at `$0982 + 4*i`. The guest
walker uses the low bytes. It walks two chains from the topmost vertex
using 8.8 accumulators and the original ROM reciprocal table. It includes
the right pixel, excludes the bottom row and preserves alternating color
nibbles. The hook checks the screen, buffers, inputs and instruction
budget before writing memory. It returns at `$01:A783` or resumes the
generated code at `$01:A75E` after a complete row. A declined offer runs
the original generated program with the shared span optimization.

Run `sh tools/host/check.sh` and `sh tools/host/spans.sh` after generation.
The scalar, span and polygon builds agreed on every host tick in the
1,444-tick intro and 650-tick Start route. The second script compares
the intro and independently runs the original GSU on a private RAM copy
for exactly the instruction count claimed at each accepted polygon.
The guest produced 21,730 offers. It accelerated 21,298, including 2,182
partial exits, and declined 432. All 23,650,491 replaced instructions
agreed at the checked boundaries, including registers, flags, ROM latch,
pending pixels and all 32 KiB of RAM. The synthetic test added 20,000
cases with 17,518 accepted and 2,482 clean declines.

The [DS polygon experiment](../tools/gpu/README.md) captures vertices at
the same entry and replays two scenes on the DS geometry engine. Direct
triangles changed hundreds of edge pixels even after adding dithering.
Textured rectangles built from exact spans reproduced both isolated
layers, but still require edge walking, texture memory and the correct
framebuffer page. Suppressing the main loop's pixel writes in a diagnostic
host run changed 1,535 of 6,830 RPIX values, all at (0,0). Retaining the
first eight columns restored those reads on this route, but RAM, VRAM and
the picture still differed. The longer
[Corneria GPU comparison](../tools/gpu/README.md#corneria-quality-and-speed-tradeoffs)
found 32 incorrect reads even with the first eight columns retained.
The two guest DMA transfers also consume the
framebuffer. Keep the synchronous CPU path in the game until the memory
and composition requirements are met.

### Experimental command and callback discovery

`DISCOVERY=1` is the default. The v0.1.0 release was built without it and
stops about 15 seconds into Training with `exit(43947)`, on a DS and in
the host replay alike (see [the Training crash](#the-training-crash)).
`DISCOVERY=0` restores that configuration for comparison. The build removes the marked command and callback blocks,
then appends the small bank fragments under `recomp/discovery/`. These
fragments declare the additional script bank, mark an instruction operand
as data, enable field discovery in bank 07 and preserve detached callback
families with plausible setters but uncertain reachability. The supplemental
inventory is used only to check the emitted registry.

From the StarFoxDS root, the measured configuration is

```sh
make debug JOBS=4 PERFORMANCE=0 DISCOVERY=1 GUEST_OPT=O1 FIT=1 POLYGONS=1 FAST_BOOT=1 \
  CLOCKS=1 CLOCK_LOOPS=1 CLIP_HEIGHT=1 HDMA_STABLE=1 GSU_CLUSTERS=1 \
  GSU_EDGE_LOCALS=1 GSU_BRANCHES=1 GSU_MASKS=1 GSU_LAYOUT=1 GSU_MATH=1 \
  GPU3D=1 GPU3D_PACE=model CONTACT=1
JOBS=4 sh tools/host/check.sh
sh tools/host/corneria.sh
sh tools/host/campaign.sh 7200
SF_CAMPAIGN_PLAY=all sh tools/host/campaign.sh 30000
sh snesrecomp-nds/tools/snesds fit --final-map build/game/game.map --elf build/game/game.elf
sh tools/cadence/boot.sh
FRAMES=17000 sh tools/cadence/flight.sh
```

Save each campaign log before starting the next run. The flight check also
needs the reference video and the timed interpreter described in the
[measurement guide](OPTIMIZATION_HANDOVER.md). Keep the debug cartridge
private because it embeds your ROM.

This configuration was tested with `snesrecomp-go` at `62ce4de` and
`snesrecomp-nds` at `77ce916`. The compiler reports its evidence in
`build/fit/targets.json`. The DS
profile uses stream-fed pushed tables, record callbacks, command walking,
direct width demand, sparse dispatch and packed flow. The broader
non-stream table scan and the scan for stored addresses were off then. Both
are on since 12-19 (`--experimental-pushed-tables` and
`--experimental-stored-targets`, see
[the second stage](#the-second-stage-and-busy-scenes)). The build checks the
generated registry for 167 commands, 52 default callbacks and 557
supplemental callbacks at M1/X0. These checks establish coverage of
known entries. Unknown script lengths and unresolved indirect branches
still need review.

On the restart route the host stopped at tick 23,579 with `$04:83D9`
as the last block. The destination `$04:805F` already existed. Repeated
JMLs into the pushed dispatcher at `$09:BADE` left earlier host calls
active until the recursion limit fired. The recompiler now emits every
long jump and every resolved table jump as a tail transfer, with or without
discovery, and preserves the guest stack. The guard stays active. Host runs also fail on missing register-width variants that
could previously leave the process exit status at zero.

The measured build retained nine conservative roots in the extra
configuration. It found the 167 commands, 52 callbacks and 557
supplemental targets through the compiler passes. The final registry
included all 1,629 known callbacks. It emitted 5,192 CPU variants
and left 31,492 bytes of final heap on the stock 4 MiB target.
Seven indirect sites remain guarded. The host campaign completed
30,000 ticks and matched all 23,579 tick records before the old failure.

#### The Training crash

Four host plays of Training on the v0.1.0 configuration stopped 885 to 985
ticks after the level began, with the recursion limit at `$04:805F` and
`SF error 1` at `$04:83D9`. The same cartridge code in the timed
interpreter stopped at the same ticks with `exit(43947)` from `0x2013ccf`,
the message a physical DS showed. With `DISCOVERY=1` the same four plays
ran 9,000 ticks without an error.

The cause was not a missing target. A long jump was emitted as a C call,
so each script command nested one more activation until the guard stopped
it. At first only discovery fixed this, and only for the dispatcher it
recognized. The recompiler now retires the activation at every such jump
(`TestJumpCyclesUseConstantHostStackNative` in snesrecomp-go). With that
change the `DISCOVERY=0` plays pass the old stop and run 2,005 to 2,236
ticks into the level. They then stop at a different fault, a dispatch miss
from `$1F:D32F` to the callback `$00:F99F`, which only discovery or
`recomp/static-callbacks.txt` supplies. Keep `DISCOVERY=1`.

The same change reduced the image. The fitted cartridge has 53,468 bytes
of final free heap instead of 28,188. (The background tilt and the
renderer that lets the DS engine transform the points came later. With
both, 29,340 bytes are free.) Training with no input ran at 50.79
FPS instead of 51.03 over ticks 1160-2030 in the timed interpreter.

#### Packed options and speed

Only `-fpacked-flow` is enabled. The first version of this profile also
set `-fpacked-narrow`, `-fpacked-literals`, `-fpacked-families` and
`-fdirect-routes`. That build ran one unsplit 30,424 byte packed executor
from main RAM. In the three builds tried without flow but with literals and
families, the fit step reported "compiler layout already specified" and
skipped the split. With flow alone
the split works and an 8,156 byte executor stays in ITCM. Timed
interpreter, Training with no input:

| Build | Ticks 1160-2030 (FPS) | Model time, ticks 1200-2000 (s) | Instruction cache misses | Final free heap (B) |
| --- | ---: | ---: | ---: | ---: |
| v0.1.0 configuration | 52.6 | 14.656 | 3,621,752 | 4,444 |
| All packed options and direct routes | 47.8 | 16.306 | 5,631,387 | 22,884 |
| `-fpacked-flow` only | 51.0 | 15.078 | 3,564,983 | 28,444 |

With no packed option the image is 13,852 bytes too large. The three builds
without flow missed by 23,036 to 53,244 bytes.

The stock timed interpreter completed the 225-update flight in 21.897 s,
compared with 14.975 s in the original. Treat this as **timing only**.
The flight script exits nonzero because the full reference check fails.
The GPU3D path draws the picture outside guest VRAM. It matched the
palette and page pair at all 226 checkpoints, but only 203 of 225 update
intervals matched the original. The same GPU3D host replay before these
changes produced a byte-identical Corneria log. No matching pre-change
DS timing is available to attribute a speed difference to this work.

### Background height while rolling

On a physical DS the mountains and ground jumped away from the 3D scene for
a moment and came back. The cause was not timing. In flight BG3 holds a
vertical offset for every 8 pixel column of BG2. Level flight writes 32 equal
offsets. A roll tilts the horizon by stepping them, up to about 31 lines from
one side to the other. The DS renderer only followed equal offsets and
otherwise used BG2's ordinary scroll, which stays at 232 in this game. So the
background snapped to a fixed height whenever the ship banked.

`video_mode2.h` now shows a smooth tilt level at the middle column's offset.
Background height error against the original renderer, Training with scripted
input, 167 pictures between ticks 1490 and 2238, in lines:

| Strip | Before: median / mean | After: median / mean |
| --- | ---: | ---: |
| Left | 11 / 13.6 | 6 / 6.8 |
| Middle | 15 / 13.2 | 1 / 4.6 |
| Right | 11 / 12.9 | 6 / 6.5 |

The means include pictures where the match failed because the ship covered the
strip, the picture was between two updates, or the original flashed (below).
The sides remain off by up to half the tilt because the DS shows the horizon
level. The next section replaces this with a real tilt.

In the same flight the original tints the whole screen cyan. The tint was
already strong at tick 1740 and still fading at 1824. The DS does not show
it: uniform fixed-colour adds are only mapped for Mode 1. Not fixed here.

### Background tilt while banking

`TILT=1`, on by default, tilts the mountains and ground with the ship. It sets
`SNESDS_VIDEO_MODE2_TILT` in snesrecomp-nds, which shows BG2 on the DS's
affine background (DS BG3 in DS mode 3). `TILT=0` restores the level
background above.

The original turns BG2 with two shears. The BG3 table steps the height of
every 8 pixel column, by up to 31 lines across the screen. HDMA steps the
horizontal scroll by one pixel every 20 to 45 lines, up to 9 pixels down the
screen. Both are straight lines within a pixel, so one affine matrix holds
them and no HBlank DMA is needed. BG2 uses 149 tiles in flight, and no tile
appears in two palettes.

Training with scripted input, every third DS picture outside the cyan flash,
against the best matching original picture of the 40 ticks before. Errors in
lines:

| Measure | Level background | Tilt |
| --- | ---: | ---: |
| Tilt error, left side: mean / largest | 4.5 / 11 | 0.35 / 2 |
| Tilt error, right side: mean / largest | 5.0 / 14 | 0.37 / 3 |
| Height error, left strip: median / mean | 4 / 5.3 | 0 / 1.9 |
| Height error, middle strip: median / mean | 1 / 1.6 | 0 / 1.5 |
| Height error, right strip: median / mean | 5 / 5.4 | 0 / 1.5 |

The tilt error is a side strip's height error less the middle strip's. The
height errors that remain are equal in all three strips: the two flights are
at slightly different moments of the ship's climb. From one picture to the
next the background moves at most 6 lines on the DS and 7 in the original, so
the tilt does not jump when it starts, ends or crosses zero. Sampled at every
guest tick, no banked frame was shown level, in Training or in a Corneria
flight that followed the map and briefing.

Cost, in the 4 MiB timed interpreter over ticks 1160 to 2030:

| Training run | Level background | Tilt |
| --- | ---: | ---: |
| No input | 50.79 FPS | 50.48 FPS |
| Scripted input | 45.09 FPS | 44.90 FPS |
| Free heap after boot | 53,468 bytes | 48,668 bytes |

The same change fixes the message box. It sat 17 lines too low while the 3D
layer was on, which cut off its third line of text.

Differences that remain: the original moves whole 8 pixel columns and leaves
the leftmost one untilted, while the DS slopes smoothly. Not yet checked on a
physical DS.

### Idle audio and the shared bus

The ARM7 used to check the audio queue in main RAM every few microseconds
while idle, about half of its time here. On a physical DS the timing probe's
version of that wait slowed uncached ARM9 work by up to 19%. The idle loop
now watches the IPC register and looks at main RAM once per 1,024 rounds.

The timed interpreter has no bus contention, so it can only show that nothing
else changed: Training ticks 1160-2030 ran at 51.2 FPS before and 51.0 after,
and the 9,950-tick scripted flight and the boot test passed. The gain in the
game has not been measured on hardware.

Still in main RAM for audio: the event queue (64 KiB), echo buffers (32 KiB),
the pitch table (32 KiB) and about 4.4 KB of ARM7 code. ARM7's own 96 KiB is
full except for its stacks. Moving the code into VRAM bank C would take about
4 KiB from a sample cache that has been measured 99% full. Not tried.

### Waiting, sound replies and message text

Four things held the game up in places where little was being drawn
(12-18, emulator only):

- **The last picture.** A game that was late still waited for the VBlank of
  the picture before. It now runs on and captures a later frame
  (`SNESDS_PRESENT_SKIP_LATE`). Scenes go to the DS 3D engine at their own
  flip, from two buffers, because sending one while a swap was pending waited
  for the same VBlank.
- **Sound replies.** `$02:8E8E` sends one effect at a time and asks `$2143`
  once per tick whether the driver took the last one. Each live answer
  stopped the ARM9 for about 5.8 ms until the ARM7 had caught up, 108 times
  in 1,200 ticks of the busy flight. `SNESDS_RELAXED_PORTS=1` answers from the
  ARM7's last published reply when that is newer than the game's last write.
- **Message text.** The Super FX text programs (`$01:B4EE`, `$01:B529`,
  `$01:B509`) drew the open message again pixel by pixel for every picture.
  [text.h](../port/text.h) does it natively. Board RAM, instruction count and
  the registers left behind equal the original's in 2,602 recorded runs.
- **The beam.** The wait at `$03:BD97` polled the beam position, which moves
  in coarse steps here, for thousands of rounds on the map and the briefing.
  It now skips to the line it waits for.

Guest ticks per second in the timed stock interpreter, the same recorded
input on both cartridges. Full speed is 60.1.

| Scene | Ticks | Before | After |
| --- | --- | ---: | ---: |
| Training, no input | 1160-2030 | 55.1 | 60.2 |
| Training, steering and firing | 1160-8000 | 49.4 | 57.4 |
| The same, busiest part | 2400-3600 | 49.1 | 59.2 |
| The same, through a ring with its number | 2424-2458 | 29.0 | 55.1 |
| Controls screen | 1100-1500 | 31.7 | 46.0 |
| Mission map | 1800-1960 | 21.5 | 58.4 |
| Planet zoom | 1960-2050 | 20.6 | 24.4 |
| Briefing | 2050-3000 | 19.0 to 21.0 | 60.1 |

Training still drops to 52 to 55 in ticks 4000-6000 and 8800-10400. Final
free heap went from 29,340 to 82,300 bytes: the original 3D program left the
cartridge, and the second scene buffer took back 15 KB. The scripted
Training flight sent all of its 826 sound effects. 787 of them started in the
tick they were asked for, and the longest wait was 90 ms, against 75 ms with
live replies. That count is from an earlier build of this round, before a
reset or upload also dropped old replies.

The planet zoom before the briefing was the slowest part left; the next
section has it. The debriefing has no recorded route and was not measured.
Sound was not listened to on hardware.

### Planet zoom, loading and the checkpoint

Measured 12-18 in the timed stock interpreter, the same recorded input on
both cartridges. "Before" is the cartridge of the section above.

- **The planets.** The Super FX programs of the map (`$01:B807`, `$01:CBF6`
  and `$01:CC59`) are native now ([planet.h](../port/planet.h),
  [results](../tools/gpu3d/README.md#the-planets-of-the-map)). The zoom runs
  before every stop, so each level starts with it.
- **The empty picture.** Clears and copies of the Super FX picture leave out
  the rows that hold nothing
  ([picture.h](../port/picture.h)).
- **The checkpoint.** Most blocks only take their constant off the clock
  budget. They no longer call the complete checkpoint
  (`SR_DEFINE_COARSE_CLOCK_CHECKPOINT`). The port has its own list of
  functions for the fast instruction memory ([itcm.txt](../port/itcm.txt)):
  the pixel and copy helpers of the dropped programs made room for it.
- **Waiting for the sound driver.** Most of a sound upload was not the
  transfer. `$03:B12E` asks the driver whether it is ready, and each question
  gave the SPC700 two or three cycles and cost about 0.1 ms: 10,355 and 17,359
  questions in two uploads of the Corneria route. The wait now gives the
  SPC700 half a millisecond per question ([upload.h](../port/upload.h)).
- **The boot list.** The driver itself, 10 KB, now goes straight into sound
  memory as well. `FAST_BOOT` has nothing left to speed up and is off with
  `UPLOAD=1`, which gives the sample cache its 8 KB back.
- **Three loops.** `$02:F15C` and `$03:CD2F` clear video memory lap by lap
  before a change of scene (0.73 s and about 0.3 s) and `$1F:F52B` counts to
  65,536 at power-on. Each now takes one step
  ([loading.h](../port/loading.h)). On the host 1,299 of
  1,300 ticks equal the original loops' in VRAM, colors, picture, board RAM
  and registers. The other one is the tick that the count no longer needs.

| Scene | Ticks | Before | After |
| --- | --- | ---: | ---: |
| Training, steering and firing | 1160-10400 | 56.84 | 58.32 |
| The same, slow stretch | 4000-6000 | 54.01 | 56.44 |
| The same, slow stretch | 8800-10400 | 53.49 | 55.84 |
| Controls screen | 1100-1500 | 46.0 | 54.3 |
| Planet zoom | 1960-2050 | 24.4 | 57.9 |
| Corneria with its loading | 3600-4200 | 52.1 | 58.5 |

| Loading, campaign route | Before | After |
| --- | ---: | ---: |
| Power-on to guest tick 12 | 9.76 s | 4.04 s |
| All pauses over 60 ms up to tick 5800 | 20.3 s | 4.5 s |
| Into Corneria, ticks 3647-3663 | 1.68 s | 0.40 s |
| Second sound upload, ticks 4560-4565 | 1.34 s | 0.41 s |

Final free heap went from 82,300 to 149,476 bytes. Memory was never what
limited the uploads: the transfer is a copy from the ROM into sound memory,
and the time went into questions. The longest pauses left are 0.87 s at
power-on and 0.50 s before the controls screen.

Sound memory was compared with the original transfer's on the host route.
At the five ticks broken down by page (4, 7, 100, 700 and 1290), the
differences lie in the driver's variables (pages 0 to 3), the echo buffer
(`$2C00-$3BFF`) and page `$FE`, whose contents change while the driver runs.
The uploaded program and music are equal. The notes played are not a match
one for one: 249 of the original's 321 key-ons appear in the same order, and
365 were played in all. Uploads end at other ticks, which shifts the music
against the recorded input. That this explains every difference was not
shown. Sound was not listened to on hardware.

Training still drops to about 56 in its slow stretches. The game's own
65816 code takes 8.9 of the 17.6 ms per tick there (profile of ticks
4400-5600, one build earlier), spread over some 40 routines, none above
6.2% of its blocks. No recording reaches a stop that is not round or the
debriefing, so the scaler was compared only with the original program.

Paths not taken:

- Keeping sound lists in the freed memory. One or two would fit, but
  reading the ROM was 12 ms of an 8.5 s upload when it was profiled.
- Running the game's hottest routines as direct or promoted code instead of
  compact records. An earlier measurement showed no gain. That was wrong as a
  general rule: the [next section](#the-second-stage-and-busy-scenes) does it
  for every busy block, and the packed runner went from 2.61 to 1.15 ms per
  tick in the second stage.

### The second stage and busy scenes

On a DS the cartridge of the section above ran the first stage well, fell to
the low 40s FPS in busy places near its end, and was slow from the start of
the second stage, which then stopped with `exit(43947)`.

**The stop.** `$03:FB8A` pushes `$FBAE` by hand, picks one of eight flight
path commands and jumps through the table at `$FB9F`. Each command returns to
`$03:FBAF`, which was not in the cartridge: no path of the first stage uses
it. `DISCOVERY=1`, the default, now passes `--experimental-stored-targets`:
the recompiler looks for a pushed return address up to 16 instructions before
the jump. In this game it adds exactly that one address, so the bank files do
not name it. The scan for tables of pushed returns is on as well
(`--experimental-pushed-tables`). The objects those paths create name
callbacks in banks `$08` to `$0A`. All 15 path scripts were walked for them,
and the six that were missing are in the bank files. The Continue screen
would have stopped the earlier cartridges as well.

To look for more of these, [tour.sh](../tools/host/tour.sh) enters each of
the 19 stages of the three routes through the map and flies it for 9,000
ticks with a full shield. All 19 pass. That does not cover what only other
play reaches. [warp.sh](../tools/warp.sh) copies a debug cartridge that
starts at a chosen stage or at the Continue screen.

**The last two Super FX programs of the picture** are native too: the model
of the Continue screen (`$01:840A`, in [gpu3d.h](../port/gpu3d.h)) and the
outlines of the scene wipe (`$01:D68B`, [wipe.h](../port/wipe.h)).

**The slow scenes.** The number of models was not the reason: sending them
took about 1.2 of 17.3 ms per tick. The time went into the game's own
code.

- **Busy blocks in the compact form.** All of the game was stored as packed
  records. The blocks that run at least once per tick in any stage are now
  ordinary C ([compact-hot-pcs.txt](../recomp/compact-hot-pcs.txt), written by
  [hot.sh](../tools/host/hot.sh)).
- **The object list.** Every update walks the live objects (about 17) five
  times: the draw list, a pass after drawing, the nearest sound, ships that
  fly by, and the contact table. All five are native
  ([objects.h](../port/objects.h)). The draw list is the longest and takes a
  due interrupt itself between two objects. The other four leave the pass to
  the translated code when an interrupt is near.
- **Contact checks.** The native version knew objects with one box only.
  Larger objects have a list of boxes that turn with them, and the original
  shifts each offset bit by bit. [contact.h](../port/contact.h) now does the
  whole call, boxes and rotation included. At first it left one call in six
  to the translated code because an interrupt or the end of a drawing was due,
  and the slowest second of stage 1 stayed at 52 FPS. Now it does its work first and lets the time
  pass afterwards, with each interrupt at its own moment.
- **Sound replies.** The only read of `$2143` at `$02:8EB9` compares the reply
  with the last command in `$1F51`. A mismatch leaves game state unchanged
  and the game asks again on the next tick. With `SNESDS_RELAXED_PORTS=1`
  and `SNESDS_EARLY_ECHO_MASK=0x08`, the first poll can return a mismatch
  immediately. If work is pending, a match can return early only after
  ARM7 verifies that the sound driver copied this particular write back to
  the port. The routine for `$2140` resends the command on mismatch, so
  that port stays synchronous.

**Measured impact of verified replies.** The stock 4 MiB melonDS interpreter
ran with timed ARM9 caches and a full shield. Both builds include the stage
fix and all the game optimizations above. The comparison holds the controller
value at game entry identical on every tick because the same key script
can produce different X/Y inputs. The baseline has relaxed ports with the
early echo mask off. Each window covers 3,000 updates. The low is the slowest
60 consecutive updates, checking every starting tick. Full speed is 60.1 FPS.

| Flight | Echo mask | Average FPS | Low FPS | ARM9 ms per update | Audio sync calls |
| --- | --- | ---: | ---: | ---: | ---: |
| Stage 2, ticks 5600–8600 | Off | 59.56 | 53.47 | 15.42 | 276 |
| Stage 2, ticks 5600–8600 | **0x08** | **60.10** | **56.30** | **13.65** | **10** |
| Stage 1, ticks 9600–12600 | Off | 60.10 | 56.94 | 13.48 | 206 |
| Stage 1, ticks 9600–12600 | **0x08** | **60.09** | **58.53** | **12.23** | **4** |

The earlier reports sampled every tenth start. That method gives 54.56 to
57.30 FPS in stage 2 and 57.20 to 58.53 FPS in stage 1. The corrected build
left 232,540 bytes free on ARM9. These figures have not been verified on a DS.

During the first 13,480 Training updates, the corrected build and the earlier
synchronized-match implementation sent the same 1,833 bytes to port 3.
All 914 nonzero commands received a matching echo. Four repeats had no
intervening zero echo, down from six at the same input positions. The
driver can suppress such repeats. An echo confirms delivery, and playback
timing can still vary.

`sh tools/objects/check.sh` runs the native passes and the translated ones
side by side in all 19 stages and compares memory, registers and flags. The
last run compared 838,075 passes, 535,989 of them contact checks, without a
difference, and left out 543 that an interrupt split. The contact checks may
leave other values in A, X and Y, which the caller does not read. The time of
a pass is a fit to the original's clocks. Neither the draw list nor the
contact checks are compared when an interrupt falls inside them.

The pictures of the second stage were compared as well: 2,391 launches drawn
by the original Super FX program, 1,842 of them in the stage, and again by the
native renderer. Every scene is complete and 1.7% of the pixels differ on
average. One thing is missing: in two pictures at the start of the stage,
while the cockpit moves past the eye, the original fills the lowest rows with
one face and the native renderer leaves them black.

**Other approaches tested**

- One loop over the objects instead of five. The passes run at different
  moments of an update and each uses what the one before wrote.
- More blocks as C. At one run in two ticks (1,215 blocks instead of 769) the
  work per tick stayed the same within 0.1 ms, for 14.6 KB of heap.
- Fewer or simpler models. They were not what took the time.
- The missing cockpit face. It shows for about a tenth of a second.

### Effects, the bottom rows and timekeeping

Three faults seen on a DS with v0.3.0, and the cost of the guest clock.

**The bomb and other colour effects.** The game draws the blast by adding a
fixed colour to the backgrounds inside a window whose edges change per line,
after about three ticks of a flash over the whole picture. The shared
renderer had this effect for Mode 1 only, and the stages are Mode 2. The
addend was also refused when the game selects an empty subscreen, which the
SNES replaces with the fixed colour. The colour plane takes DS BG3 at
priority 1, so the renderer packs the backgrounds and the 3D picture into
priorities 2 and 3 while the effect shows. The plane's one tile lies in an
area that BG1 may borrow. The first version gave it back one picture late,
which showed the circle and lost the flash before it.

**The bottom rows.** The game blanks the SNES from display line 190 of the DS
picture. With no layer on, the DS showed the backdrop colour there. An HBlank
channel now sets the master brightness to black for blanked lines. It uses the
first channel whose own registers stay constant. One was free in every picture
checked from stages 1 and 2.

**The voice before a mission.** The next sound upload stopped the driver while
"good luck" was still playing. The original reaches that upload later, because
its loading takes longer. `sf_up_finish_clip` holds an upload until 60 ticks
after the last sound effect command seen when the upload begins. Display
frames continue during the wait. The deadline stays fixed even if the sound
driver has yet to acknowledge the command.

**The guest clock.** It took 1.84 ms of every tick in stage 2. Four changes:

- An armed budget in the short checkpoint path is the permission to skip
  everything else (`clock_inline.h`). The handlers of an interrupt arm one too.
- HDMA's share of the clock is measured every eighth display frame, and again
  when a raster line changes (`sr_hdma_clocks_hold`).
- A drawing that the port runs natively receives its time once, at its end
  (`sr_gsu_defer`), not once per screen line. A drawing that is still running
  at the end of a display frame keeps the lines it has had
  (`sr_gsu_credit`). Without that the game drew 2 to 4% fewer pictures.
- Checks for the game's own wait loops and scheduled sites use one table byte
  per block.

These emulator measurements compare v0.3.0 with the original prototype
(`27d3bd8`), before the scheduler review and flight cap. Stage 2 inputs
shift by 43 ticks to account for the voice. Hardware timings remain unverified.

| Flight | Build | FPS | Slowest second | ARM9 work per tick | Clock per tick | Pictures |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Stage 1, ticks 9600-12600 | v0.3.0 | 60.09 | 58.5 | 12.27 ms | 1.76 ms | 644 |
| Stage 1, ticks 9600-12600 | Prototype | 60.10 | 59.2 | 11.75 ms | 0.91 ms | 648 |
| Stage 2, ticks 5600-8600 | v0.3.0 | 60.10 | 57.4 | 13.77 ms | 1.84 ms | 920 |
| Stage 2, ticks 5643-8643 | Prototype | 60.10 | 57.1 | 12.92 ms | 1.10 ms | 922 |
| Stage 1, all of it | v0.3.0 | | 58.5 | 12.20 ms | | 2,669 |
| Stage 1, all of it | Prototype | | 56.6 | 11.67 ms | | 2,662 |
| Stage 2, all of it | v0.3.0 | | 55.1 | 14.04 ms | | 1,826 |
| Stage 2, all of it | Prototype | | 54.0 | 13.11 ms | | 1,748 |

Work per tick includes time spent waiting for the bus, not the idle wait for
the next VBlank. The slowest seconds are now those with a bomb on screen, which
v0.3.0 did not draw. Seconds that need more than 14.5 ms per tick fell from 42
to 20 of 99 in stage 2 and from 10 to 4 of 183 in stage 1. Two builds that
differ by one line were 0.4 ms apart in stage 1, so smaller differences than
that say nothing. 228,348 bytes stay free on ARM9.

**Movement is per picture.** The game moves everything by a fixed step per
picture and does not look at how long the picture took. Over 3,318 pictures of
stages 1 and 2 on the host, the camera went 62 units forward per picture,
whether the picture took 3, 4, 5 or 6 ticks. Of 14,971 object steps across two
pictures of different length, 14,724 were closer to the same step per picture
and 247 to the same step per tick. So the pace of the game is its picture rate:
drawing more pictures through the game's own loop makes it faster.

**Other approaches tested or left out**

- Full-screen colour through the palette instead of a plane. It cannot follow
  the circle, and the 3D picture does not use the palette.
- Brightness from a VCOUNT interrupt. It costs an interrupt per frame, and
  a DMA channel is free.
- Reading the voice's state from the ARM7 before an upload. It is exact, but
  needs a new message. The fixed wait was enough for the reported clip.
- Constant costs for blocks in shared compact bodies and for blocks above 508
  clocks. Estimated at 0.1 ms per tick together. Needs the generator.
- Blocks without a checkpoint of their own. Estimated at 0.2 to 0.3 ms per
  tick. Needs the generator.

### In-between pictures

The standard builds include experimental interpolation with the switch off (`GLIDE=2`). The game moves everything
once per picture (the section above), 13 times a second in level 1 and 18 in
level 2, so more pictures through its own loop would be a faster game. Smooth Motion
leaves the loop alone. The DS draws the scene it already has again at every
refresh, with every object part of the way from where the last picture had it
(`port/glide.h`). Game speed, input and objects do not change.

`GLIDE=1` starts with it on, `GLIDE=2` with it off. `GLIDE=0` omits it. `SMOOTH MOTION` in the
bottom screen's menu (the next section) turns it on or off. A move goes from the
last picture to the new one, which shows things about 2.3 to 2.6 refreshes
late. Off shows the new picture at once. Both show a picture one refresh
(17 ms) later than a cartridge without `GLIDE`. The delays come from the
picture times of one run of each level (2,609 and 1,624 pictures) put through
the rule below. They are not measured on a DS.

How it works:

- The scene is drawn in the VBlank interrupt (`SNESDS_3D_REFRESH` in
  snesrecomp-nds), not by the game's ticks, so a late tick does not hold a
  picture back. Scenes need four buffers instead of two.
- The flip keeps what the old code read there: palette 7, BG1's scroll and the
  texture palette. A move begins when the frame of that flip is published.
- An object is found again by its address in work RAM and its shape, which the
  native draw list pass (`OBJECTS=1`) records. On the host 96.2% of 12,703
  objects in level 1 and 94.4% of 8,313 in level 2 were in the scene before
  too, and no two shared a key.
- Ground dots, stars and new objects move as the camera does between the two
  scenes, from its position in work RAM (`$C1`, `$C3`, `$C5`) and its matrix in
  board RAM (`$D2`). For the dots, a grid that wraps, this was right to 2.5
  units in 99 of 100 pictures. The position at `$C6` in board RAM is stale in
  level 1.
- The stars go by `$C6`, the camera that the game placed them with. In flight it
  moved exactly as the other one did. In the intro it moves 16 units a picture
  while the ships' camera moves 62. Before this the intro's stars went by the
  ships' camera: in a film of every refresh a star jumped back two pixels with
  each picture and then went forward three. Now it goes one way. The other stars
  of the intro are a flat background that scrolls one pixel per picture, which
  has no step in between.
- The matrix of a flat shadow has an axis without length. The test for large
  turns took that for a turn, so such shadows moved but did not turn on the way.
  In a recorded flight of level 1 this was 1,804 of 13,724 objects. The 142 left
  turn by more than 60 degrees.
- A move takes the mean of the last four pictures plus half a refresh. Of the
  rules tried on the recorded picture times this left the steps most even for
  its delay: 0.19 of the mean step (0.22 in level 2), against 1.77 (1.56) with
  one jump per picture.
- The tilted background and sprites that move by at most 32 pixels, such as the
  sight in level 2, take the same part of their way at the same refresh.
- Level 2's asteroid belt draws tiles in several palettes, which the tilted
  layer could not show: it stayed level and jumped with each picture. Such
  tiles now get a copy per palette (`SNESDS_VIDEO_TILT_COPIES`, on with
  `GLIDE` only), so the belt tilts and moves too.
- A spark moves by its own speed once per picture, so its record in the scene
  holds that last step and needs no match. On the host 4,901 of 5,081 sparks of
  level 2 stood where this step begins in the picture before. The other 180 were
  new. The recorded flights of level 1 and Training have none.
- The faces of a burst shape fly along their normals, by a distance that the
  object counts up by one per picture. The scene holds the normal, and the
  distance takes its way like the object's place. Against the game's own rule
  this is up to 1.5 units per step of the distance further out.
- A scaled text, such as the number of a ring, moves and grows like a
  billboard.
- A camera step over 400 units, an object step over 1,000 units or a turn over
  60 degrees is shown at once.

Shown at once too, so still at the game's rate: the turning marker lines around
the sight, the bomb's circle (a color window), flashes and the status bars.

Measured in the emulator with the inputs of the section above, against the same
code without `GLIDE`:

| | Level 1 | Level 2 |
| --- | ---: | ---: |
| ARM9 work in the window, ms per tick | 11.75 -> 11.89 | 12.92 -> 13.58 |
| ARM9 work in the whole level | 11.67 -> 11.93 | 13.11 -> 13.77 |
| Slowest second, ticks per second | 56.6 -> 56.0 | 54.0 -> 50.5 |
| Seconds above 14.5 ms per tick | 4 -> 11 of 183 | 20 -> 35 of 99 |
| Pictures of the game in the level | 2,662 -> 2,676 | 1,748 -> 1,825 |

Placement moves such numbers by some 0.4 ms. In a first build the functions of
the feature alone took 0.74 ms per tick in level 1 and 0.65 in level 2, most of
it for sending the scene. Over whole levels one picture takes 0.55 to 0.71 ms in
the interrupt on average and 1.5 ms at most. It also takes 49 KB of heap. With the feature off in
the same cartridge, 93 of 120 refreshes of a flight in level 1 repeated the
picture; with blended pictures 2 did.

Sparks, fragments and texts added at most 0.15 ms per tick to the whole-level
work, which is within what placement alone does. In a film of level 2 the
pattern of some 60 sparks used to change by 56 to 69% of its pixels at every
fifth refresh and by about 9% between. Now it changes by 19 to 37% at each.

`sh tools/gpu3d/glide.sh` checks the moves in a made-up world.

Paths not taken:

- Recording each scene once as a command list and sending it by DMA with only
  the matrices changed. It should remove most of the 0.5 ms.
- Going on from the new picture by as much as the last step instead of moving up
  to it. It was not late, but every turn and stop overshot. On a DS it looked
  jerky, so it was taken out.
- Keeping turned matrices at full length. A blended turn of 60 degrees shrinks
  a shape by up to 13% half way.
- Delta time in the game's own code. It would mean rewriting every object.

### Bottom-screen menu and picture limit

`MENU=1`, the default of a `PERFORMANCE=1` build with the 3D engine, puts a menu
on the bottom screen (`port/menu.h`, with `SNESDS_TOUCH_MENU` in snesrecomp-nds).
The game uses every button, so it is worked by touch:

- `SMOOTH MOTION` turns the in-between pictures on or off. Included by default and initially off.
- `FX FRAME LIMIT` is the most Super FX pictures a second in flight, 10 to 20. The
  rest of the game still runs 60 times a second.
- `VOLUME` has ten steps and silence. The loudest is the loudness without a menu.
- `DEBUG` shows the status panel and `SCREEN OFF` turns the bottom screen off,
  its light included. Any tap brings the menu back and does nothing else.

An error turns the screen on and shows the panel and its message. The game
reads its message font from the ROM. On menu open, `port/menu.h` draws
the starfield behind the title and controls using the shared menu's
background callback. The settings last until power-off.

The limit exists because the game moves everything once per picture, so a scene
with little in it plays faster. Level 2 starts at some 18 pictures a second.
`LIMIT` sets the first value, 15 by default. It makes the
Super FX drawing take longer, so the game waits as it does for a slow picture.
Music and timers that count ticks are not slowed. Drawings end at most once per
period on average, and one that is late by up to a tick does not move the next.
Only pictures with the status bars count, so the intro, the map and the launch
keep their pace.

On the host, the first 400 pictures of level 2:

| Limit | none | 10 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 20 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Pictures a second | 17.94 | 10.04 | 12.03 | 13.02 | 13.97 | 14.89 | 15.74 | 16.48 | 17.21 | 17.94 |

High limits fall short because single pictures take longer than the period.

Measured in the emulator against a cartridge without menu and limit, with the
same inputs and `GLIDE=1`. Flights with another limit go differently:

| | Level 1 | Level 2 |
| --- | ---: | ---: |
| ARM9 work in the whole level, ms per tick, limit 20 | 11.93 -> 11.83 | 13.77 -> 13.64 |
| The same, limit 15 | 11.93 -> 11.52 | 13.77 -> 11.88 |
| Seconds above 14.5 ms per tick, limit 15 | 11 -> 9 of 183 | 35 -> 7 of 99 |
| Pictures of the game in the level, limit 15 | 2,676 -> 2,555 | 1,825 -> 1,482 |

The limit 20 row is from a build without the two fixes to the stars and shadows
above.

Paths not taken:

- Limiting by whole ticks per picture. It allows only 20, 15, 12 and 10.
- Holding back the flip instead of the drawing. The game would already have
  moved its objects for the picture after it.
- A limit for every scene. The intro and the launches follow their music.
- Saving the settings. The cartridge writes no file today.

### Static callback coverage

Shooting in Corneria used to stop the game with `SF error 1`. The trap
was the RTL at `$1F:D32F` with M=1 and X=0, and the missing targets were
`$06:A21D` (fire) and `$06:8783` (fire while steering).

`$1F:D2A6` runs one object slot X. It checks three optional callbacks,
with the address word at `$7E:1CD0`, `$1CD3` or `$1CD6,X` and the bank byte
two bytes later. Then it checks the primary callback at `$16`/`$18,X`.
For each callback it pushes `$1F:D32F` and the target minus one, then
returns with RTL. Every target therefore starts with M=1 and X=0. The
original build relied on explicit declarations and simple field matches.
The fields are filled from these sources:

- Literal stores of an address and a bank byte. The `auto_rtl_fields`
  directive pairs most of them. A `func` line covers the rest, where the
  bank byte is stored on another path or the store uses absolute,Y.
- The object directory at `$00:A83D`. Its records are four bytes, its
  selectors run from `$00` to `$F5`, and `$F6` is null. Level-script
  commands `$00`, `$26`, `$70`, `$74` and `$76` copy a record into the
  primary callback.
- The spawn table `$1F:D17C` used by `$1F:D146`, with six-byte records.
  The staging slot `$1786`/`$1788` is copied by script command `$66`.
  The slot `$1FEF`/`$1FF1` is written at `$09:94B7`, `$09:95AA` and
  `$09:9636`.
- Level scripts, interpreted at `$03:EDAB` with the bank in `$1FF4`.
  Commands `$86` and `$0A` name a callback at +11, `$72` at +6, and `$2C`
  and `$7A` name call targets. Command `$78` is followed by inline code,
  entered M1/X0, that returns the next stream index in X.
- Object scripts, with the handler table at `$04:807C`. Command `$60`
  installs a primary callback. Command `$70` (handler `$04:9DB8`) is
  followed by inline code that returns the next stream offset in A.

All level-script roots were walked statically: the literal `$1FF4` and
`$16FD` writers, the `$05:8000` header, the level table at `$1F:EC1E` and
the course table at `$03:D69D`. The walk covered 10,123 stream positions
in banks 05, 0D and 1F. Pairs and stream positions were followed until no
new target appeared. The complete static set is 1,629 targets, 608 of
them new, plus `auto_rtl_fields` in bank 07. In the original build,
adding that set raised the decode entries
from 5,974 to 13,812. Without the 30 object-script snippets it produced
13,643 variants, 259 unresolved indirect sites and 42 MB of C, against
5,922, 77 and 20 MB on main. Its ARM9 link overflowed EWRAM by 1,768,276
bytes. It also needs `data_region 07 FB44 FB45`. Otherwise the four-way
expansion of the JML target `$07:FB35` decodes the operand of an
`ORA #$80` as an opcode under M=0 and exceeds the 12,000-instruction
decoder limit.

The default set is limited to the Corneria route. It holds 52 entries
in `recomp/bank00.cfg`, `bank04.cfg`, `bank06.cfg` and `bank0d.cfg`:

- the 30 object-script `$70` snippets and the `$60` callback `$00:FAA5`;
- the literal stores `$06:A21D`, `$06:A22A`, `$06:8783` and `$06:F42E`;
- the 17 `$78` snippets reached from the Corneria script at `$0D:DC8C`.

`recomp/static-callbacks.txt` lists the other 557 targets by cfg. The
recompiler reads only `bank*.cfg`, so the list does not change the
build. Appending every section gives the same 13,812 entries. The
directory initializers that the Corneria script selects are not in the
default set. A trial link of the default set plus those 11 targets and
`$09:EFC6` overflowed EWRAM by 34,740 bytes in the measured
configuration. `$07:CF7C` alone took 22 KB of ARM code. Nine further
targets in banks 08 to 0A, from literal stores and object-script command
`$60`, took about 35 KB in an earlier trial. No target from either group
ran in the host plays below. Any of them would have stopped the game with
`SF error 1`.

Measured configuration of
[the handover](OPTIMIZATION_HANDOVER.md#reproduce-the-measured-build),
compared with `fastmain`:

| Measure | `fastmain` | Default set |
| --- | ---: | ---: |
| CPU variants | 5,922 | 6,063 |
| Unresolved indirect sites | 77 | 77 |
| Stub markers | 342 | 348 |
| ARM9 text | 2,683,736 | 2,710,920 |
| Final free heap | 77,604 | 50,468 |
| Packed primary handlers | 75 | 76 |
| Corneria 4951–5851 | 28.633 s | 29.285 s |

The Corneria host log matched the main build byte for byte. The
`check.sh` and `corneria.sh` summaries matched `fastmain`'s. The DS
flight matched `fastmain` at all 901 guest boundaries and 226 ordered
images. The flight never runs the new code. The 0.652 s loss probably
comes from placement: instruction misses fell from 65.4 to 63.3 million
and read misses rose from 56.1 to 60.3 million. The plain build has
103,468 bytes of free heap.

`SF_CAMPAIGN_PLAY=all` fires, steers in four directions and holds A, B,
X, L and R in turn. After a game over the route returns once through
the controls screen. On the plain build `all` entered the level at host
tick 2,877. Game overs came at 12,470 and 28,072, with the second level
start at 18,479. `fire` and `both` reached their first game overs at
11,828 and 12,188. After its restart `fire` reached the level again at
17,897 and a second game over at 26,848. No run stopped with an SF error within 40,000 ticks
(`fire`, `both`) or 60,000 ticks (`all`). In the measured configuration the
route entered the level at host tick 4,151. Game overs came at 17,588
and 38,279, with the second level start at 24,842. There was no SF
error through 60,000 ticks. The DS ran that build with the host's
campaign keys for 21,000 refreshes. All 8,495 guest ticks matched the
host's phase and GAMEFRAME, and both error words stayed zero. The final
picture shows level play. No run reached the end of the level or
the boss. Callbacks outside the default set remain untested.

Paths not taken:

- `--experimental-exact-direct-call-mx` or `--prune-proven-call-mx`.
  Either could cut the four variants that each new JSL or JML target
  receives, which is most of the complete set's size. Both change the
  existing generated code.
- Paging cold callback code from the cartridge.
- Extending `auto_rtl_fields` to absolute,Y pairs, and table directives
  for the four- and six-byte records.
- A host-only build with the complete set.

### Known differences

- The Super FX code sometimes plots just outside the configured height.
  At game frame 38 a PLOT at `$01:AAC2` wrote color 14 at (69,192).
  The column-major address aliases (77,0). The following transfer differed
  at game frame 39. A temporary host diagnostic discarding row 192
  matched all 410 sampled intro and 60 early title phase-6 VRAM checksums
  against the corresponding reference scene's set. The ordinary path
  matched 369 and 50 respectively. This comparison ignores timing and
  ordering. [Snes9x](https://github.com/snes9xgit/snes9x/blob/master/fxinst.cpp)
  has an optional height check. [ares](https://github.com/ares-emulator/ares/blob/master/ares/sfc/coprocessor/superfx/core.cpp)
  maps the pixel through the tile address. The shared GSU keeps the latter
  behavior pending independent hardware evidence.
- The shared Mode 2 renderer handles uniform BG3 offsets and the opening
  wipe. Varying offsets across columns still use ordinary scrolling.
- The mission-select map, its zoom into Corneria and the briefing use
  Mode 3. BG1 is 8bpp: the Super FX draws the icons, the CPU copies them
  into the hidden tile page and BG12NBA flips pages about every nine game
  frames. BG2 is 4bpp. The cut to black subtracts white from every layer
  (CGWSEL `$20` with no color window), and the zoom subtracts white from
  BG2 only. The shared renderer maps these with `SNESDS_VIDEO_MODE3`, which
  this port enables. Without it the DS showed only the sprites over the
  backdrop. On the stock emulator the static map at tick 2556 matched the
  host frame pixel for pixel at 5-bit color. DS captures of the zoom
  and the briefing looked right on 12-18; the cut has not been checked.
- Early flight reaches the measurement window. Later indirect calls,
  audio quality, picture parity and hardware timing remain unverified. Retain the dispatch guards when extending coverage.

## Original implementation gates

The following notes describe the starting point at `c5f935c8`.

- `internal/rom/mapper.go` rejects extension types above `$05`. Keep that
  guard until a board implementation can handle `$13`, relocated CPU code
  and GSU execution. Treating this input as ordinary LoROM would hide
  missing device behavior.
- `runtime/src/core/cpu_state.c` routes system-bank `$30xx` accesses through
  hardware registers. Its cartridge window starts at `$6000`.
  `runtime/src/core/common_rtl.c` currently returns zero or drops the
  write for unknown registers. Cover both direct register helpers and
  general CPU accesses when adding the board.
- `runtime/src/snes/dma.c` passes a RAM size of zero in `dma_rom_span`.
  Under the plain LoROM formula, `$70:2C00` can alias ROM offset `$082C00`.
  Test with different bytes in ROM and working RAM to catch a false hit.
  Cover both resident and paged ROM, span endpoints and ownership changes.

First compare the startup `$01:B301` launch, its register trace and the
8 KiB copy against a reference. Then compare the `$01:D68B` round trip,
the `$01:AC1D` CPU overlap, both VRAM transfers and IRQ ordering.
For each optimized path record entries, completions, fallbacks and
mismatches against scalar execution. Only compare speed after the same
events, shared memory and display state agree.
