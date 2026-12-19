# StarFoxDS

StarFoxDS is a **proof-of-concept demo** of *Star Fox* for the original Nintendo DS and DS Lite. It runs in 4 MiB of RAM and uses the DS 3D hardware to draw ships, terrain and effects.

**New in v0.4.0** — Adjust flight speed and volume from the touch screen, check performance or turn off the bottom screen while you play.

[Download the v0.4.0 demo](https://github.com/DerrickGold/StarFoxFXDS/releases/tag/v0.4.0) · [Release notes](RELEASE.md) · [Build guide](https://github.com/DerrickGold/StarFoxFXDS/blob/v0.4.0/BUILDING.md)

| Title | Mission map | Corneria |
|:---:|:---:|:---:|
| ![Star Fox title screen with the Start prompt](screenshots/title.png) | ![Mission map from Corneria to Venom](screenshots/map.png) | ![The Star Fox team taking off over Corneria](screenshots/corneria.png) |

## Touch controls

<table>
<tr>
<td width="256"><img src="screenshots/both-screens.png" width="256" height="384" alt="Flying through a gate on Corneria above the touch menu set to 15 FPS and full volume"></td>
<td>
<p><strong>FX FRAME LIMIT</strong> sets the maximum number of Super FX pictures per second in flight. Tap − or + to choose between 10 and 20. The default is 15. The game moves once per picture, so lowering the limit slows flight. Music and mission timers keep their pace.</p>
<p><strong>VOLUME</strong> has ten steps plus mute.</p>
<p><strong>DEBUG</strong> shows game updates per second under <code>FPS</code> and pictures displayed per second under <code>Shown</code>. Each picture can take several updates.</p>
<p><strong>SCREEN OFF</strong> blanks the lower screen and turns off its backlight. Tap anywhere to wake it or to return from the debug panel.</p>
<p>Settings last until power-off.</p>
</td>
</tr>
</table>

All screenshots, including [Training](screenshots/training.png), come from the v0.4.0 release running in melonDS with 4 MiB of RAM.

## Try the demo on a DS

1. Extract **`StarFoxDS-v0.4.0.zip`** and copy **`StarFoxDS.nds`** to your flashcart.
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

- **Loading** can leave the top screen black briefly while the sound driver starts.
- **Graphics** use the DS 3D renderer. Polygon edges, transparency, dithering and some transitions can look different from the SNES.
- **Testing** covers Training and selected campaign routes in melonDS. See the [release notes](RELEASE.md) for the test results and remaining differences.

When [reporting an issue](https://github.com/DerrickGold/StarFoxFXDS/issues),
include the mission, console, flashcart or emulator, and a photo of both
screens if possible. Please keep ROMs and save data out of reports.

## Build from source

Install GNU Make, Go 1.27.4 or newer and BlocksDS through Wonderful. The commands below build the tagged demo. See the [build guide](https://github.com/DerrickGold/StarFoxFXDS/blob/v0.4.0/BUILDING.md) for experimental smooth motion and other build options.

```sh
git clone --branch v0.4.0 --recurse-submodules https://github.com/DerrickGold/StarFoxFXDS.git StarFoxDS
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
