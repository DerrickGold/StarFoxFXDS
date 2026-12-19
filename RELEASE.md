# StarFoxDS v0.3.0

This proof-of-concept demo runs on the original Nintendo DS and DS Lite with 4 MiB of RAM. The main change in v0.3.0 is a fix for the campaign stopping in the Stage 2 asteroid belt.

## What changed

- The recompiler now finds the return address used by the Stage 2 script. The build also includes missing callbacks for flight paths and the Continue screen.
- Busy scenes spend less time updating objects and checking collisions. Frequently executed game code now runs as compiled C.
- The game can accept a verified sound command reply while the ARM7 finishes other audio work. This reduces waiting during combat.
- The DS now draws the Continue screen model and the scene wipe directly.

## Installation

1. Extract **StarFoxDS-v0.3.0.zip** and copy **StarFoxDS.nds** to a DLDI-capable flashcart.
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

## Test results

The v0.3.0 release cartridge loaded `sf.sfc` from a virtual flashcart in the 4 MiB melonDS interpreter with ARM9 cache timing enabled. It completed 561 game updates during the startup check without a runtime or Super FX fault.

A separate Stage 2 replay in the same emulator averaged 60.10 game updates per second. The slowest 60 consecutive updates ran at 56.30 per second. Each 3D picture can take several updates. This replay used a development build with a full shield and recorded inputs.

Desktop checks compared 838,075 object and collision passes across 19 stages against the translated code. All compared passes matched. These checks exclude passes split by an interrupt and cover only the tested routes.

The renderer can differ from the SNES in polygon edges and transparency. A small part of the cockpit can briefly appear black at the start of Stage 2. Sound timing can also differ.

Please include the mission, hardware or emulator, flashcart and any
on-screen error when [reporting an issue](https://github.com/DerrickGold/StarFoxFXDS/issues).
