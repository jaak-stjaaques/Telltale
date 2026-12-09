# TELLTALE

<p align="center">
  <img src="docs/screenshots/boot.png" width="320" alt="TELLTALE boot screen: eight thin strings, each showing faintly the standing wave it sings, a red ribbon streaming across them and a small green one below">
  <img src="docs/screenshots/home.png" width="320" alt="HOME page: a telltale ribbon on a stay showing the wind, eight strings drawn as the standing waves they sing, each its harmonic; WIND, GUSTS, TURBULENCE, DIRECTION">
</p>
<p align="center">
  <img src="docs/screenshots/strings.png" width="320" alt="EDIT STRINGS page: a bar for each of the first 16 harmonics, how readily the string rings on it; MATERIAL, SUSTAIN, BRIGHT, BREATH">
  <img src="docs/screenshots/harp.png" width="320" alt="EDIT HARP page: the ladder of harmonics 1 to 16, each string's whirls as a red dot and the harmonic it holds as a green ring; TUNING, GAUGES, HARMONICS, LOCK">
</p>

> [!WARNING]
> Tested on a real FM-1, but use at your own risk.

TELLTALE is an **Aeolian harp** on the **M‑VAVE FM‑1**: eight strings that nobody plucks. **The wind plays them.** You
tune the harp with the keys; the weather decides what it sings. *A telltale* is the ribbon tied to a sail that shows
the wind.

- **How a harp sings in the wind**: behind a string the air sheds little whirls, left, right, left, right. Their rate
  rises with the wind. When it comes near one of the string's **harmonics**, the string catches it and sings that
  harmonic. So the wind does not choose notes, it chooses harmonics: and as every string here has its own thickness
  (**GAUGES**), every string sings a different one. Chords out of the overtone series, always in tune.
- **The weather** on HOME: **WIND**, **GUSTS** (swells and lulls, at random), **TURBULENCE** (flutter, string to
  string), **DIRECTION** (which side of the harp takes the wind). **Hold SEL: a gust of your own.**
- **The keys only tune the harp.** A middling wind sings the key you pressed (on the strings' 4th harmonic); more wind,
  higher harmonics. **TUNING**: UNISON (as a real Aeolian harp), OCTAVES, FIFTHS, TRIAD, CHORD (play a chord: the
  strings share it out).
- **LOCK**: from whirls drifting through the harmonics, breathy, to strings snapping onto a harmonic and holding it
  until the wind has clearly moved on. **HARMONICS**: ALL, PURE (no "blue" 7th, 11th, 13th), OPEN (octaves and fifths),
  ODD, LOW.
- **Four materials** (ALGORITHM): **GUT**, **STEEL**, **GLASS** (stiff: stretched, bell-like harmonics), **BOTTLE**
  (odd harmonics only, hollow). Waveguide strings, driven by the wind all the time.
- The ARP: **puffs of wind**, string by string. The SEQ: 32 steps of tunings. The motion lanes: **record a weather**
  that comes back every bar. An LFO on the wind, the direction, the strings' tension, their brightness or the lock.
  A reverb and a tempo echo; 8 sounds and 8 USER slots; 48 scales. Every button does what it says; one page each.
- **Dinghy inside**: MIDI clock sync, MIDI in and out, USB audio, FM‑1 Mirror, the backup page.

[Read the operator manual](docs/OPERATOR-MANUAL.md) · [Credits and licenses](LICENSING.md) · [Changelog](CHANGELOG.md)

**Version 0.0.1** builds as `telltale_0.0.1.fwsc` (on the `build` branch; a tagged release: `telltale-0.0.1.fwsc`). The
host tests and the sound check pass.

**On an iPhone or iPad** ([RemoteFM1](https://github.com/Quixotic7/RemoteFM1IOS)): `telltale_0.0.1.rfm1`, on the
`build` branch beside the `.fwsc`. Open it on the iPhone and choose RemoteFM1 (or Add firmware… on its firmware page):
TELLTALE then runs in the app, with your FM-1 (on the RemoteFM1 firmware) or the on-screen panel as its controls, the
knobs' names and values shown as you turn them. Nothing is installed on the FM-1. Built on GitHub by
[FM1VST](https://github.com/Quixotic7/FM1VST)'s tools with this repository's glue (`remotefm1/`).

## Build

TELLTALE builds like [Dinghy](https://github.com/zvenson/dinghy), the platform it is written on: Python 3 with Pillow,
the JieLi toolchain (`tools/get_toolchain.sh`) and three files of the JieLi AC79 SDK, then `sh build.sh` (macOS:
through Docker). `sh tests/run_host.sh` runs TELLTALE on your computer: the screens as PNG, the sound as WAV;
`python3 tests/sound_check.py` checks the tuning, the harmonics, the calm, every sound and the worst case. Every push to
`main` builds the package on GitHub and leaves it on the `build` branch.

## Credits

TELLTALE is written on [Dinghy](https://github.com/zvenson/dinghy) by zvenson (its platform, MIDI clock sync, MIDI,
mirror and backup kit), which carries the [Felucca](https://github.com/hugelton/Felucca) and
[SLOOP](https://github.com/isod89/sloop-fm1) platform work, as [BOURDON](https://github.com/jaak-stjaaques/Bourdon) has
it. The scales, the SEQ, the motion lanes and the look of the pages come from BOURDON,
[LARSEN](https://github.com/jaak-stjaaques/Larsen), [SINEFX](https://github.com/jaak-stjaaques/SineFx),
[SWELL](https://github.com/jaak-stjaaques/Swell), [LOOPHEADS](https://github.com/jaak-stjaaques/LOOPHEADS-public) and
[BUOY](https://github.com/jaak-stjaaques/BUOY). The screen font is [IBM Plex Mono](https://github.com/IBM/plex). The
idea is the wind's: harps left in windows since the 17th century, and the singing of wires and power lines.

The firmware is distributed under [GPL-3.0-only](LICENSE). The [full credits](LICENSING.md) keep the upstream notices
and list the separately licensed assets.
