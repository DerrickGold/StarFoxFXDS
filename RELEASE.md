# StarFoxDS v0.2.0

This proof-of-concept demo targets the original Nintendo DS and DS Lite
with 4 MiB of RAM. It fixes the Training crash reproduced in v0.1.0 and
shortens loading at startup and between scenes.

> [!WARNING]
> **Physical DS confirmation is pending.** In v0.1.0, one hardware run
> reached 46–50 FPS in Training and crashed after about 15 seconds. The
> screenshots show the earlier demo in melonDS. They are not hardware
> performance measurements for v0.2.0.

## What changed

- Fixed a Training crash caused by script jumps accumulating return calls.
  Callback discovery is enabled by default to handle a later script transition.
- Shortened sound uploads and screen clears. The mission map and planet
  zoom now use native drawing routines.
- Moved more 3D work to the DS graphics hardware, including model transforms
  and in-scene text. The background now banks with the ship, and dialogue
  boxes show all three lines.

## Installation

1. Extract **StarFoxDS-v0.2.0.zip** and copy **StarFoxDS.nds** to a DLDI-capable flashcart.
2. Put your own headerless US revision 2 dump beside it as **sf.sfc**.
   If your launcher omits the game path, put the dump at the card root.
3. Start **StarFoxDS.nds**. The screen can stay black briefly while sound loads.

The archive excludes the SNES ROM. The required file is 1,048,576 bytes
and has SHA-256 `82e39dfbb3e4fe5c28044e80878392070c618b298dd5a267e5ea53c8f72cc548`.
No Super FX BIOS is required.

The separate **StarFoxDS.nds.sha256** file covers the ZIP and extracted
cartridge. With all three files in one folder, run
`shasum -a 256 -c StarFoxDS.nds.sha256` on macOS or
`sha256sum -c StarFoxDS.nds.sha256` on Linux.

## Test coverage and limitations

The v0.2.0 cartridge loaded `sf.sfc` from a virtual flashcart in the
melonDS interpreter with 4 MiB of RAM and ARM9 cache timing enabled.
Training reached 11,054 game ticks and the campaign reached 6,745 ticks
through early Corneria. Neither run reported a runtime or Super FX fault.

Training averaged 58.46 game ticks per second between ticks 1,160 and
10,400. Each 3D picture takes several ticks. With the same inputs, the
in-game frame counter reached 2,520 at tick 10,400 versus 2,576 in an
earlier development build. The replay confirms progress past the original
crash, but the timing difference remains unexplained.

The DS 3D renderer approximates some effects, and audio timing can differ
from the SNES. Later missions and a full playthrough remain unverified.

Please include the mission, hardware or emulator, flashcart and any
on-screen error when [reporting an issue](https://github.com/DerrickGold/StarFoxFXDS/issues).
