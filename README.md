# PSP-Live

A beat maker and music studio for the **Sony PSP** and the **PS Vita**.
Arrange a song, play synths, chop samples, mix, sing with autotune, and play it live by launching
clips on a grid.

Made by **@skerhex**. Home page: **Better PSP** (the site).

PSP-Live is a port of DS-FL by y2krazy, a beat maker for the Nintendo DSi.
It is free software under the GPL-3.0. It is inspired by FL Studio and is not affiliated with or
endorsed by Image-Line.

## What it does

- **Live view**: a grid of clips. Each one starts on the next step, beat or bar (you choose), and a
  whole scene launches at once. **Live FX** pads (stutter, filter, crush and more) while it plays.
- **Playlist**: 16 tracks with a colour for each, mute / solo / record on every track, copy and
  paste, undo and redo, start from any bar.
- **Channel rack**: drums, samples and synths in every pattern, 16 to 64 steps.
- **Piano roll**: scales, grid down to 1/64, slides, velocity.
- **Syrum**: a wavetable synth with its own editor and presets. Every pattern keeps its own preset.
- **Sampler**: BPM and key detection, chops a loop into slices.
- **Voice**: record from the PSP microphone, autotune, live monitor with headphones, several takes.
- **Mixer**: fader, pan, distortion, compressor, EQ and delay per track, plus the master.
- **Export**: save songs, bounce to WAV or to one WAV per channel.
- **Looks**: the Better theme by default, plus other colour themes, and a built-in help guide (the
  **?** button) with numbered screenshots.

## Screenshots

<p align="center"><img src="docs/screens/splash.png" width="420" alt="Start screen"></p>

| | |
|---|---|
| <img src="docs/screens/playlist.png" alt="Playlist"><br>**Playlist**: 16 coloured tracks | <img src="docs/screens/live.png" alt="Live view"><br>**Live view**: launch clips on a grid |
| <img src="docs/screens/rack.png" alt="Channel rack"><br>**Channel rack** | <img src="docs/screens/piano.png" alt="Piano roll"><br>**Piano roll** with scales |
| <img src="docs/screens/synth.png" alt="Syrum"><br>**Syrum**, the wavetable synth | <img src="docs/screens/sampler.png" alt="Sampler"><br>**Sampler**: slices, BPM and key |
| <img src="docs/screens/mixer.png" alt="Mixer"><br>**Mixer** | <img src="docs/screens/voice.png" alt="Voice"><br>**Voice** with autotune |
| <img src="docs/screens/pads.png" alt="Live FX"><br>**Pads** and **Live FX** | <img src="docs/screens/help.png" alt="Help guide"><br>**Help guide**: 23 pages |

## Install (PSP)

You need a PSP with custom firmware.

1. Connect the PSP by USB and copy the `PSP` folder to the root of the Memory Stick.
2. The app is `PSP/GAME/PSP-Live/EBOOT.PBP`, next to the `data` folder.
3. Start **PSP-Live** from Game > Memory Stick.

Your own sounds: WAV files in `data/samples/`, drum kits in `data/kits/`. Exports go to
`data/exports/`.

## Install (PS Vita)

You need a Vita with HENkaku / Enso and VitaShell.

1. Copy `PSP-Live-Vita.vpk` to the Vita (USB or FTP with VitaShell).
2. Open it in VitaShell and press Cross to install it.
3. Start **PSP-Live** from the LiveArea.

**Updating:** you only need the new `eboot.bin` (Vita) or `EBOOT.PBP` (PSP). Close the app and
replace that one file in `ux0:app/PSPLIVE01/` (Vita) or `PSP/GAME/PSP-Live/` (PSP). Your songs and
sounds are not touched.

## Controls

On the Vita you can also use the touch screen and drag with your finger.

| Control | What it does |
|---|---|
| D-pad or analog nub | moves the pointer over the whole screen |
| Cross | clicks where the pointer is (held: drags knobs, notes, faders) |
| L + Cross, R + Cross | L + tap, R + tap (in the piano roll: delete, slide) |
| L + Circle, R + Circle | undo, redo |
| R or Square + D-pad | scrolls the piano roll, turns the knob, changes pattern with Square |
| Circle | closes the window open over the rack |
| START, SELECT | play / stop, pattern or song |
| ? button (bottom right) | opens the help guide |

More details (voice recording, scales, playlist, screens) are in [`psp/README.md`](psp/README.md).

## Build it yourself

PSP, with Docker, from the project folder:

    docker run --rm -v "$PWD":/work -w /work/psp pspdev/pspdev make

This makes `EBOOT.PBP`. The `psp` workflow in `.github/workflows` does the same on GitHub.

PS Vita, with [VitaSDK](https://vitasdk.org) installed (`VITASDK` set):

    make -C vita

This makes `eboot.bin` and `PSP-Live.vpk` in `vita/build`. `make -C vita PUBLIC=1 BUILD=build-public`
builds the public version with the free sounds only. After changing a header, delete the old object
files (`rm -f vita/build/.*.o vita/build/*.o`) so everything is rebuilt.

The code is in `source/` (shared with the original DS-FL engine), `psp/` (PSP and Vita platform
code, the start screen, the help guide), `vita/` and `tools/`.

## Credits and license

- DS-FL by **y2krazy**, GPL-3.0. PSP-Live keeps that license: see [`LICENSE`](LICENSE).
- PSP and Vita port, Live view, Better theme, drum kits and the rest of PSP-Live: **@skerhex**.
- Fonts: Inter, Jost and Montserrat, SIL Open Font License 1.1. Third-party pieces are listed in
  [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
