# StarFoxDS v0.1.0

The first experimental release for the original Nintendo DS and DS Lite
runs in 4 MiB of RAM. It uses hardware 3D rendering for supported scenes,
ARM7 audio and an external SNES cartridge image.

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

The release loaded from a virtual FAT card in the 4 MiB melonDS interpreter
and reached Corneria through the title and map. The first 225 flight
updates took 15.82 seconds, about 95% of the original speed for that
window. Initial loading and the approach are excluded.

The DS 3D renderer approximates some effects. The flight passed the
runtime fault checks, but the full SNES picture and frame timing comparisons
still differ. Later missions and real flashcart performance are unverified.
Please report the mission and hardware or emulator details with any issues.
