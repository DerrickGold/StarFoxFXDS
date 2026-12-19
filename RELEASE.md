# StarFoxDS v0.4.1

The release cartridge now includes **Smooth Motion**. It starts **OFF**. Tap the switch at the top of the lower screen to try it in flight. Tap again to return to the original motion. Restarting the game restores the default.

## What changed

- The DS draws intermediate pictures between the game’s Super FX frames. Turning this on smooths movement while keeping the game’s own flight speed and update rate.
- **FX FRAME LIMIT** still defaults to 15. It controls how often the game advances in flight. Use it to change flight speed independently of Smooth Motion.
- Smooth Motion is experimental. Including the switch uses about 49 KB of extra heap and adds one display refresh of latency even while off. Turning it on can add more visual delay.

If you already have v0.4.0, replace **StarFoxDS.nds** on your flashcart and keep your existing **sf.sfc**.

## Installation

1. Extract **StarFoxDS-v0.4.1.zip** and copy **StarFoxDS.nds** to a DLDI-capable flashcart.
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
| [Campaign](screenshots/both-screens.png) | 7,300 | Title, mission map, launch and early combat on Corneria with Smooth Motion off |
| [Training](screenshots/training.png) | 4,540 | Switched Smooth Motion on and off twice, changed the flight limit and volume, opened the debug panel and turned the bottom screen off and back on |

The switch started off in both runs. In one 400-update Training sample with Smooth Motion on, the renderer drew 398 pictures from 94 game scenes. With it off again, a later 400-update sample produced 96 pictures from 96 scenes. The flight limit stayed at 15 during both samples.

Host tests passed for the opening sequence, sound upload timing, Super FX scheduling and 2,074 motion cases. The motion tests cover the optional interpolation code.

## Known limitations

These checks cover the opening routes on an emulator. This release still needs testing on a physical DS. Polygon edges, transparency and sound timing can differ from the SNES. During the Training volume test, the mixer briefly reported zero gain. We have not checked whether that was audible on hardware. A small part of the cockpit can briefly appear black at the start of Stage 2.

Please include the mission, hardware or emulator, flashcart and any on-screen error when [reporting an issue](https://github.com/DerrickGold/StarFoxFXDS/issues).
