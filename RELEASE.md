# StarFoxDS v0.4.0

StarFoxDS is a proof-of-concept port for the original Nintendo DS and DS Lite with 4 MiB of RAM. This release puts flight speed, volume and the debug panel on the touch screen.

## What changed

- **FX FRAME LIMIT** sets a ceiling of 10–20 Super FX pictures per second in flight. The default is 15. The game moves its objects once per picture, so a lower limit slows flight. The setting leaves music and the mission map at their normal pace.
- **VOLUME** adjusts the mix from mute to full volume. Tap **DEBUG** for performance counters or **SCREEN OFF** to blank the bottom screen and switch off its backlight. Tap again to return to the menu. Settings last until power-off.
- The renderer now handles the bomb flash and darkens the blank rows at the bottom of the picture. A short delay before the next sound upload lets the “Good luck” voice clip finish.
- The CPU scheduler spends less time checking the clock and credits Super FX work already completed when a picture takes multiple updates.

**Experimental smooth motion** is available in source builds. The downloadable cartridge uses `GLIDE=0`. Build with `make release GLIDE=1` to enable interpolation or `GLIDE=2` to include the switch with interpolation initially off. Both options use additional memory and add display latency.

## Installation

1. Extract **StarFoxDS-v0.4.0.zip** and copy **StarFoxDS.nds** to a DLDI-capable flashcart.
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

## Release checks

The release cartridge loaded `sf.sfc` from a virtual flashcart in melonDS with 4 MiB of RAM, the interpreter and ARM9 cache timing enabled. Both replays ended without a runtime or Super FX fault.

| Replay | DS display frames | Observed in the release build |
| --- | ---: | --- |
| [Campaign](screenshots/both-screens.png) | 7,300 | Title, mission map, launch and early combat on Corneria |
| [Training](screenshots/training.png) | 4,540 | Flight limit changed from 15 to 16 and back, volume changed and returned to full, debug panel opened and closed, bottom screen blanked and woke up |

Host tests passed for the opening sequence, sound upload timing, Super FX scheduling and 2,074 motion cases. The motion tests cover the optional interpolation code.

## Known limitations

These checks cover the opening routes on an emulator. This release still needs testing on a physical DS. Polygon edges, transparency and sound timing can differ from the SNES. A small part of the cockpit can briefly appear black at the start of Stage 2.

Please include the mission, hardware or emulator, flashcart and any on-screen error when [reporting an issue](https://github.com/DerrickGold/StarFoxFXDS/issues).
