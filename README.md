# StarFoxDS

StarFoxDS is a **proof-of-concept demo** for the original Nintendo DS and
DS Lite. It demonstrates *Star Fox* running in 4 MiB of RAM with hardware
3D rendering. The port needs substantial work before it can support
reliable gameplay.

> [!WARNING]
> **Hardware testing is still needed.** In v0.1.0, Training ran at
> **46–50 FPS** on a physical DS and crashed after about 15 seconds.
> The v0.2.0 fix passed a Training replay in melonDS. Stability and
> performance on a physical DS still need confirmation.

[Download the v0.2.0 demo](https://github.com/DerrickGold/StarFoxFXDS/releases/tag/v0.2.0) · [Release notes](RELEASE.md) · [Build guide](https://github.com/DerrickGold/StarFoxFXDS/blob/v0.2.0/BUILDING.md)

| Title | Mission map | Corneria |
|:---:|:---:|:---:|
| ![Title screen with the Start prompt](screenshots/title.png) | ![Mission map showing the route from Corneria](screenshots/map.png) | ![Flying over Corneria in pursuit of two targets](screenshots/corneria.png) |

These 256 × 192 captures show v0.1.0 in melonDS. In the
[dual-screen Corneria capture](screenshots/both-screens.png), the panel
reports 58.4 emulated video ticks per second (`FPS`) and 14.9 displayed
pictures per second (`Shown`).

## Try the demo on a DS

1. Extract **`StarFoxDS-v0.2.0.zip`** and copy **`StarFoxDS.nds`** to your flashcart.
2. Name your own headerless US revision 2 dump **`sf.sfc`** and put it beside the NDS file. The archive excludes the SNES ROM.
3. Launch **`StarFoxDS.nds`** from the flashcart menu. Allow time for the initial sound upload. The top screen can stay black during loading.
4. Press **Start** at the title and follow the control selection and mission prompts. Loading can pause the picture between scenes.

A typical flashcart layout looks like this.

```text
/homebrew/StarFoxDS/
    StarFoxDS.nds
    sf.sfc
```

If the launcher omits the game path, put the ROM at **`/sf.sfc`** on the
card root. The game checks the image on startup. No Super FX BIOS is needed.

| Required SNES cartridge | Value |
| --- | --- |
| Game | Star Fox, USA, revision 2 |
| Format | LoROM without a copier header |
| Size | 1,048,576 bytes |
| SHA-256 | `82e39dfbb3e4fe5c28044e80878392070c618b298dd5a267e5ea53c8f72cc548` |

If the loader rejects your file, run `shasum -a 256 sf.sfc` on macOS,
`sha256sum sf.sfc` on Linux or `Get-FileHash .\sf.sfc` in PowerShell.
Renaming a different revision will still fail the check.

## What to expect

- **Training** has a fix for the crash about 15 seconds into the level. The v0.2.0 cartridge reached 11,054 game ticks in a 4 MiB melonDS replay without hitting that fault.
- **Loading** is faster at startup and between scenes. A short black screen during the initial sound upload is normal.
- **Graphics** now include a background that banks with the ship and a dialogue box that shows all three lines. The DS 3D renderer can still differ from the SNES in polygon edges, transparency, dithering and timing.
- **Performance** varies by scene. The bottom panel counts game ticks under `FPS` and displayed pictures under `Shown`. A single picture can take several ticks.
- **Coverage** is limited. Later missions and a complete playthrough remain unverified.

When [reporting an issue](https://github.com/DerrickGold/StarFoxFXDS/issues),
include the mission, console, flashcart or emulator, and a photo of both
screens if possible. Please keep ROMs and save data out of reports.

## Build from source

Install GNU Make, Go 1.27.4 or newer and BlocksDS through Wonderful.
The [build guide](https://github.com/DerrickGold/StarFoxFXDS/blob/v0.2.0/BUILDING.md)
covers toolchain paths, the performance settings and the replay checks.

```sh
git clone --branch v0.2.0 --recurse-submodules https://github.com/DerrickGold/StarFoxFXDS.git StarFoxDS
cd StarFoxDS
make release ROM=/path/to/sf.sfc
```

Plain `make` also produces the external-ROM cartridge, ZIP and checksum
file in `build/release/`. For local emulator tests, `make debug` embeds
your ROM. Keep the debug cartridge private.

[snesrecomp-go](https://github.com/DerrickGold/snesrecomp-go) translates the
65C816 and Super FX programs to C. [snesrecomp-nds](https://github.com/DerrickGold/snesrecomp-nds)
provides the DS hardware layer. ARM9 runs the translated code and prepares
the display. ARM7 runs the SPC700 and mixes audio.

StarFoxDS is an independent fan project. The [MIT license](LICENSE) applies
to original port code, tools, tests and documentation. It excludes game
content, generated game code and screenshots. See [notices and credits](NOTICES.md).
