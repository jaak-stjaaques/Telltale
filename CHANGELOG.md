# Changelog

## 0.0.1

The first TELLTALE, on Dinghy (taken from BOURDON 0.0.1's platform).

- **An Aeolian harp**: eight waveguide strings, driven all the time by the wind's whirls (a vortex street). The whirls'
  rate rises with the wind and falls with the string's thickness; near one of the string's harmonics, the string
  catches it and sings it. Every string has its own GAUGE: at one wind, each sings a different harmonic.
- **The weather** on HOME: WIND, GUSTS (slow swells and lulls, at random), TURBULENCE (fast flutter), DIRECTION (which
  side of the harp takes the wind; the strings are spread left to right). **SEL**: a gust of your own, as long as you
  hold it (ENV: ATTACK, RELEASE, GUST).
- **The keys tune the harp** (they play no notes): the strings stand two octaves under the key, so a middling wind on
  the 4th harmonic sings the key itself. TUNING: UNISON, OCTAVES, FIFTHS, TRIAD, CHORD (the keys held together share
  the strings). GLIDE: how the pegs slide.
- **Four materials** (ALGORITHM): GUT, STEEL (a little stiff: stretched harmonics), GLASS (stiffer, clearer), BOTTLE (a
  closed pipe: odd harmonics only). SUSTAIN, BRIGHT, BREATH (the wind itself, heard).
- **HARMONICS** the strings may take (ALL, PURE, OPEN, ODD, LOW) and **LOCK**: from whirls drifting through the
  harmonics to strings snapping onto one and holding it.
- The ARP: **puffs of wind**, string by string, each on a harmonic, RANGE octaves up a pass. The SEQ: 32 steps of
  tunings, and the motion lanes: record the weather. An LFO on WIND, DIRECTION, TENSION, BRIGHT or LOCK.
- SPACE (a reverb) and a tempo ECHO; 8 sounds and 8 USER slots; 48 scales, PURE, CONCERT; MIDI (CC 20 wind, 21 gusts,
  22 direction, 80 a gust).
- **RemoteFM1**: `telltale_0.0.1.rfm1`, TELLTALE built for the iPhone and iPad app (FM1VST's tools, the glue in
  `remotefm1/`), with the knobs' names and values live.
- The sound check: the tuning on the 4th harmonic within 5 cents, the 2nd and 3rd harmonics, silence in a calm, every
  sound, everything turned up at once under the limiter.
