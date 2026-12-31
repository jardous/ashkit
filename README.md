# Ashkit 0.1.0

Ashkit is a sample-free drum instrument for Linux, available as CLAP and LV2.
The [Blood](https://github.com/anomalyco/blood) engine synthesizes each strike
from oscillators, resonators and filtered noise. A C++20 adapter connects the
engine and the interactive X11 editor to the host.

## Listen

Compare **Ashkit** and **Bloodshot** with the same individual hits and a
four-bar groove at 96 BPM. The two kits are matched for loudness.

[![Watch the Ashkit and Bloodshot kit comparison (34 seconds)](demos/kit-comparison.jpg)](https://cdn.jsdelivr.net/gh/jardous/ashkit@c5fbe72/demos/kit-comparison.mp4)

[Download the video (MP4, 2.2 MB)](https://raw.githubusercontent.com/jardous/ashkit/main/demos/kit-comparison.mp4)
| [Download the audio (24-bit WAV)](https://raw.githubusercontent.com/jardous/ashkit/main/demos/kit-comparison.wav)

<details>
<summary>View the editor screenshot</summary>

![Ashkit editor showing the playable studio kit](kit.png)

</details>

### Optional WAV files

| Stereo WAV | What to listen for |
| --- | --- |
| [Full kit loop](demos/full-kit-96bpm.wav) | 96 BPM, four bars of 4/4 (10 seconds). Kick, snare, rimshots, hats, crash, ride and a four-tom fill. Repeat the entire WAV. |
| [Four-bar groove](preview.wav) | 92 BPM, ghost notes, ride pattern and descending fill |
| [Snare](demos/snare.wav) | Center, rimshot and sidestick, each played soft then hard |
| [Ride](demos/ride.wav) | Tip, bell, shaft and choke |
| [Toms](demos/toms.wav) | Four independently ringing drums, from 126 Hz down to 72 Hz |

These are 48 kHz, 16-bit listening examples. The plugin generates its sound
without loading any of them. Run `blood run` in this directory to render them.

## File sizes

Each plugin includes the editor artwork and generates all drum sounds in real
time. No sample library is required. Sizes are rounded from the x86-64 Linux
build of Ashkit 0.1.0 and may vary with the toolchain.

| Component | Size |
| --- | ---: |
| CLAP plugin (`Ashkit.clap`) | 782 KiB |
| LV2 bundle (`Ashkit.so` and `manifest.ttl`) | 783 KiB |
| Blood static library (`ash.a`, build only) | 855 KiB |
| Required drum samples | 0 bytes |
| Five optional WAV demos | 7.37 MB |

## Build and install

Tested with Blood 0.0.28 on x86-64 Linux. Install Clang, GNU Make 4.3 or
later, g++, xxd, the LV2 headers, Cairo, Xlib and GoogleTest. The editor tests
need a running X11 or XWayland display. The CLAP headers and their
[license](vendor/LICENSE) are included.

```sh
make test
make install
```

This installs `~/.clap/Ashkit.clap` and `~/.lv2/Ashkit.lv2/`. Rescan plugins
in REAPER and add **CLAPi: Ashkit** or **LV2i: Ashkit** to a track. The LV2
editor needs a host that supports instance access.

## Play

Choose **Ashkit** (the original default) or **Bloodshot** in the bottom left
of the editor. Switching clears ringing notes at the next audio block. Both
kits use the same AD2 map. CLAP saves the choice with the project and LV2
exposes a Kit control.

Bloodshot uses the `audio.CinemaDrum` model from the [Aorta film](https://github.com/AdelFetner/aorta/pull/65)
for the kick and four toms. The crash and ride adapt Bloodshot's bowed bronze
to stick hits with detuned resonator pairs. Snare, sidestick and hats retain
Ashkit's articulations.

Click any drum or cymbal. The snare head plays a center hit, the left rim
plays a sidestick and the right rim plays a rimshot. The upper half of the
hi-hat plays open and the lower half plays closed.

Ashkit follows the main strokes of the
[Addictive Drums 2 default MIDI map](https://support.xlnaudio.com/hc/en-us/articles/16925247222045-Addictive-Drums-2-Keymap).
Some articulations share a voice. Brush, Flexi and positional CC mappings are
not implemented.

| Instrument | MIDI notes |
| --- | --- |
| Kick | 36 |
| Snare | 38, 40, 43 center; 37, 39, 41 rimshot; 42, 44, 75 stick |
| Hi-hat | 48 through 53 closed; 54 through 59 open |
| Ride | 45, 60, 84 tip; 61, 85 bell; 62, 86 shaft; 63, 87 choke |
| Toms, high to low | 71/72, 69/70, 67/68, 65/66 |
| Crash | 46, 77, 79, 81, 89, 91, 93; choke on 78, 80, 82, 90, 92, 94 |

## Artwork

The editor embeds `studio.png` at build time. To recreate it, copy
`artwork/ashroom.blood.txt` to `src/examples/studies/ashroom.blood` in a
[Bloodshot](https://github.com/anomalyco/bloodshot) checkout. The original
render used commit `7ee8a18f6ea3727855aa17aadace62bd68ce042c`.
Run these commands from that checkout after Bloodshot setup:

```sh
./scripts/bloodshot verify ashroom
BLOODSHOT_SPP=72 ./target/ashroom --still target/ashkit.png --at f0
magick target/ashkit.png -resize 960x540 -strip PNG24:target/studio.png
```

Copy `target/studio.png` back to the Ashkit root before rebuilding.
