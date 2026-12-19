# StarFoxDS

Play *Star Fox* on an original Nintendo DS or DS Lite. This experimental
port runs in **4 MiB of RAM** and uses the DS 3D engine to draw flight
scenes. Bring a DLDI-capable flashcart and your own US revision 2 SNES dump.

[Download v0.1.0](https://github.com/DerrickGold/StarFoxFXDS/releases/tag/v0.1.0) · [Release notes](RELEASE.md) · [Build guide](https://github.com/DerrickGold/StarFoxFXDS/blob/main/BUILDING.md)

| Title | Mission map | Corneria |
|:---:|:---:|:---:|
| ![Title screen with the Start prompt](screenshots/title.png) | ![Mission map showing the route from Corneria](screenshots/map.png) | ![Flying over Corneria in pursuit of two targets](screenshots/corneria.png) |

These are native 256 × 192 captures from the release cartridge in melonDS.
[See both screens during flight](screenshots/both-screens.png) for the performance panel.

## Play on a DS

1. Extract **`StarFoxDS-v0.1.0.zip`** and copy **`StarFoxDS.nds`** to your flashcart.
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

- **Tested route** includes the title, mission map and early Corneria flight in the stock-memory melonDS interpreter using an emulated flashcart.
- **Speed** varies with the scene. A 225-update flight took 15.82 seconds against 14.98 seconds in the original, about 95% of original speed. This excludes loading and the approach. The lower screen counts video ticks separately from new 3D pictures.
- **Graphics** can differ from the SNES in polygon edges, transparency, dithering and timing. The 3D renderer uses the Super FX path for unsupported scenes.
- **Coverage** is incomplete. Later missions, a full playthrough and sustained performance on physical hardware still need testing.

When [reporting an issue](https://github.com/DerrickGold/StarFoxFXDS/issues),
include the mission, console, flashcart or emulator, and a photo of both
screens if possible. Please keep ROMs and save data out of reports.

## Build from source

Install GNU Make, Go 1.27.4 or newer and BlocksDS through Wonderful.
The [build guide](https://github.com/DerrickGold/StarFoxFXDS/blob/main/BUILDING.md)
covers toolchain paths, the performance settings and the replay checks.

```sh
git clone --recurse-submodules https://github.com/DerrickGold/StarFoxFXDS.git StarFoxDS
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
