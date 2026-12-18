# Super FX reference checks

Use the original game in Snes9x to obtain inputs and expected outputs independently
of the static compiler. Seven launch sites cover six GSU entries. The two matrix
sites exercise a positive and a negative fixed-point product. The overlap site
includes the CPU work described in [the cartridge notes](../../docs/CARTRIDGE.md).

## Capture

Run from StarFoxDS on macOS or Linux. Supply the headerless US revision 2 ROM
(CRC32 `8fc4e6d0`) and a local Snes9x libretro library. The measurements below
use the same library as the [cadence probe](../cadence/).

```sh
CORE=/path/to/snes9x_libretro.dylib  # .so on Linux
mkdir -p build
cc -std=c11 -O2 -Wall -Wextra -Werror tools/reference/gsu.c -o build/reference -ldl -lz
for site in unpack basis matrix1 matrix2 overlap word v81aa; do
    for phase in before after; do
        build/reference "$CORE" sf.sfc "$site" "$phase" "build/reference-$site-$phase.bin" || break 2
    done
done
```

The probe refuses to overwrite captures. Omit the output path for checksums
and a register dump alone. Keep captures local since they contain game data.

Each invocation boots a fresh in-memory copy with Super FX speed set to 100%
and CPU overclocking disabled. The input pulse at ticks 300–308 matches the
beginning of the Corneria recording. A jump at one CPU checkpoint transfers
control to a small 65816 probe in unused space at `$1F:BD00`. The probe copies
the GSU registers and shared RAM to WRAM and then signals completion. The
on-disk ROM, GSU instructions and launch arguments remain intact. The snapshot
copy itself takes time, so tick differences do not measure GSU execution time.

Each capture contains 64 bytes read from `$00:3000–303F` followed by 32 KiB
from `$70:0000–7FFF`. Decode 16-bit fields little-endian. Reading SFR high
acknowledges an IRQ, so the dump shows the status before that acknowledgement.
Write-only register readbacks cannot establish internal device state.

| Site | GSU entry | CPU before | CPU after | RAM CRC32 before | RAM CRC32 after |
| --- | --- | --- | --- | --- | --- |
| unpack | `01:B301` | `02:E2B2` | `02:E2CA` | `e76f631b` | `368887c7` |
| basis | `01:8295` | `03:B9AA` | `03:B9AE` | `78a38e20` | `da9225dd` |
| matrix1 | `01:823E` | `02:FC20` | `02:FC24` | `a01126e9` | `4cf6923f` |
| matrix2 | `01:823E` | `03:B96E` | `03:B972` | `266b1d0e` | `426503ee` |
| overlap | `01:AC1D` | `7E:4F27` | `7E:4F47` | `7b31d009` | `e791d706` |
| word | `01:D68B` | `02:E225` | `02:E229` | `51e1a081` | `2e8c45a3` |
| v81aa | `01:81AA` | `02:FD10` | `02:FD14` | `21562fa4` | `6a606b9b` |

The unpack post-checkpoint follows the original 8 KiB CPU copy. The probe
compares `$70:1000` with `$7F:0000` over all 8,192 bytes (CRC32 `c635bd87`).
The word round trip changes `$70:0028` from `86ca` to `86f4`.

## Compare emitted code

With a generated GSU translation unit at `build/program.c` and the
snesrecomp-go submodule initialized, compile the host verifier.

```sh
go -C snesrecomp-go run ./cmd/v2regen gsu --rom "$PWD/sf.sfc" \
    --out "$PWD/build/program.c" --report "$PWD/build/program.json"
RT=snesrecomp-go/runtime
cc -std=c11 -O2 -I"$RT/include" tools/reference/verify.c "$RT/src/snes/gsu.c" \
    build/program.c -lz -o build/verify
build/verify sf.sfc build
```

Append one site name such as `unpack` to check a subset. The verifier restores
the pre-launch shared RAM and register state, starts the GSU by writing R15
and checks the resulting RAM and registers after STOP. It repeats each test
with a budget of 65,536 instructions and a budget of one to catch state lost
between calls. A missing entry, a fault, exhausted instruction limit or
mismatch fails the run. The log includes the first differing RAM byte and
the register differences.

The runner models two relevant CPU actions. It restores the original screen
mode after the wait. It also acknowledges the STOP IRQ through `$3031` for the
IRQ-enabled cases. The startup unpack leaves the IRQ pending. These checks
cover visible register values and memory at specific boundaries. They cannot
verify interrupt latency, unobserved internal state, CPU and GSU interleaving,
or the full game. Use the unmodified cadence probe for pacing.

## Check the ARM9 translation

From StarFoxDS, after capturing the 14 files above, run

```sh
sh tools/reference/arm9.sh
```

The script expects the pinned snesrecomp-go and snesrecomp-nds submodules,
BlocksDS, and the timed runner at
`../melonDS-bigram/build-core/melonds-stock`. Set `MELONDS` to the absolute
runner path to override it. It generates C from the current image, links
a Thumb ARM9 probe with the stock linker script and SDK ARM7, then uses a
temporary NitroFS image to read the snapshots and page ROM data through the
shared DS adapter. CPU register writes go through the runtime cartridge.
The same verifier checks the registers and all 32 KiB of work RAM for both
instruction budgets. The last four words read by the runner give the stage,
pass count, comparison count and number of ROM page loads. Stage 100 marks
completion. The temporary cartridge, ROM copy and generated code are removed
on exit. Keep the original captures in the ignored build directory.

### Initial results

Both host C11 at `-O2` and ARM9 Thumb at `-Os` passed 14/14 checks on US
revision 2. The DS run used `--ram 0 --no-jit --arm9-cache timed` and loaded
12 ROM pages across the entire sequence. The probe ELF contained 932,652
bytes of text and constants, 376 bytes of data and 109,048 bytes of BSS.
Those section counts exclude the fixed ROM page buffers. This probe provides
the GSU inputs from snapshots. It omits the game CPU, audio, game video and
live interrupt scheduling. Its duration is unsuitable as a gameplay benchmark.

The automatic graph reported 64 candidate CPU launches, 36 distinct roots,
15,229 decoded addresses across 82 pages, 159 guarded Q15 sequences and
188 selected indirect transfer sites. Six distinct roots are exercised by
the seven snapshots. The standalone generated Thumb object shrank from
1,554,477 to 845,221 bytes of text and constants after sharing operation
setup and retirement. Both builds used the same input graph and
`arm-none-eabi-gcc -std=c11 -mthumb -mcpu=arm946e-s+nofp -Os`.
