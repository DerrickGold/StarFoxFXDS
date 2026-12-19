# StarFoxDS

StarFoxDS is a **proof-of-concept demo** of *Star Fox* for the original Nintendo DS and DS Lite. It runs in 4 MiB of RAM and uses the DS 3D hardware to draw ships, terrain and effects.

**New in v0.4.1** — The touch menu now includes **Smooth Motion**. It starts off. Tap the switch to try smoother animation at the same flight speed.

[Download the v0.4.1 demo](https://github.com/DerrickGold/StarFoxFXDS/releases/tag/v0.4.1) · [Release notes](RELEASE.md) · [Build guide](https://github.com/DerrickGold/StarFoxFXDS/blob/v0.4.1/BUILDING.md)

| Title | Mission map | Corneria |
|:---:|:---:|:---:|
| ![Star Fox title screen with the Start prompt](screenshots/title.png) | ![Mission map from Corneria to Venom](screenshots/map.png) | ![The Star Fox team taking off over Corneria](screenshots/corneria.png) |

## Touch controls

<table>
<tr>
<td width="256"><img src="screenshots/both-screens.png" width="256" height="384" alt="Flying through a gate on Corneria with Smooth Motion off, the flight limit at 15 FPS and volume at full"></td>
<td>
<p><strong>SMOOTH MOTION</strong> starts <strong>OFF</strong>. Tap it to let the DS draw extra pictures between the game’s own frames. This can make movement look smoother, with some extra visual delay. Tap again to switch it off.</p>
<p><strong>FX FRAME LIMIT</strong> sets the maximum number of Super FX pictures per second in flight. Tap − or + to choose between 10 and 20. The default is 15. The game moves once per picture, so lowering the limit slows flight. Music and mission timers keep their pace.</p>
<p><strong>VOLUME</strong> has ten steps plus mute.</p>
<p><strong>DEBUG</strong> shows game updates per second under <code>FPS</code> and pictures displayed per second under <code>Shown</code>. Each picture can take several updates.</p>
<p><strong>SCREEN OFF</strong> blanks the lower screen and turns off its backlight. Tap anywhere to wake it or to return from the debug panel.</p>
<p>Settings last until power-off.</p>
</td>
</tr>
</table>

The [Training screenshot](screenshots/training.png) shows Smooth Motion switched **ON**. All five captures come from v0.4.1 running in melonDS with 4 MiB of RAM.

## Try the demo on a DS

1. Extract **`StarFoxDS-v0.4.1.zip`** and copy **`StarFoxDS.nds`** to your flashcart.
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
- **Testing** covers Training and the opening of Corneria in melonDS. See the [release notes](RELEASE.md) for the test results and remaining differences.

When [reporting an issue](https://github.com/DerrickGold/StarFoxFXDS/issues),
include the mission, console, flashcart or emulator, and a photo of both
screens if possible. Please keep ROMs and save data out of reports.

## Build from source

Install GNU Make, Go 1.27.4 or newer and BlocksDS through Wonderful. The commands below build the tagged demo. See the [build guide](https://github.com/DerrickGold/StarFoxFXDS/blob/v0.4.1/BUILDING.md) for build options and the memory cost of Smooth Motion.

```sh
git clone --branch v0.4.1 --recurse-submodules https://github.com/DerrickGold/StarFoxFXDS.git StarFoxDS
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
