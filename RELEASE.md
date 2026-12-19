# StarFoxDS v0.1.0

This **proof-of-concept demo** runs in 4 MiB of RAM on the original
Nintendo DS and DS Lite. It needs substantial work before it can support
reliable gameplay.

> [!WARNING]
> **Known crash on real hardware.** In one test on a physical DS, Training
> ran at **46–50 FPS** and crashed after **about 15 seconds**.
> The roughly 58 FPS shown in the screenshots came from a different scene
> in the melonDS emulator.

## Installation

Download **StarFoxDS-v0.1.0.zip**, extract it and place **StarFoxDS.nds**
beside your own headerless US revision 2 ROM named **sf.sfc** on a
DLDI-capable flashcart. If your launcher omits the game path, place the ROM
at the card root. Allow time for sound loading at startup.

The ROM is supplied separately. Check its SHA-256 against
`82e39dfbb3e4fe5c28044e80878392070c618b298dd5a267e5ea53c8f72cc548`.

The separate **StarFoxDS.nds.sha256** file covers both the ZIP and the
extracted cartridge. With all three files in one folder, run
`shasum -a 256 -c StarFoxDS.nds.sha256` on macOS or
`sha256sum -c StarFoxDS.nds.sha256` on Linux.

## Test coverage and known issues

The 4 MiB melonDS interpreter loaded the demo from a virtual FAT card
and reached Corneria through the title and map. In the emulator, 225
Corneria updates took 15.82 seconds versus 14.98 seconds in the SNES
reference. This measurement excludes loading and the approach.

The DS 3D renderer approximates some effects. The Corneria emulator run
passed its runtime fault checks, but picture and frame timing differences
remain. The Training crash has since been reproduced and fixed in the
source. This release still contains it.
Please report the mission and hardware or emulator details with any issues.
