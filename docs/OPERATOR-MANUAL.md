# TELLTALE operator manual

## The idea in one minute

<p align="center"><img src="screenshots/boot.png" width="320" alt="The boot screen: eight thin strings, each showing faintly the standing wave it sings, a red ribbon streaming across them and a small green one below"></p>

TELLTALE is an **Aeolian harp**: a box of strings you put in an open window. Nobody plucks it. **The wind plays it.**

Behind a string in the wind, the air sheds little whirls, one side then the other, over and over. The faster the
wind, the faster the whirls; the thicker the string, the slower. When their rate comes near one of the string's
**harmonics** (its note, twice its note, three times, four times...), the string catches it and **sings that
harmonic**. A breeze, a low harmonic; a gust, a high one. Each string is a different thickness, so at the same wind
each sings a different harmonic. That is the whole instrument: chords out of the overtone series, moving with the
weather, always in tune.

```
 keys / MIDI / SEQ ─► SCALE ─► TUNING ─► 8 STRINGS (tuned two octaves under the key)
                                              ▲
 WIND, GUSTS, TURBULENCE, DIRECTION, SEL ─► WHIRLS (their rate: the wind over each string's GAUGE) ─► LOCK
                                              │
                    8 STRINGS ─┬─► SPACE (reverb) ─┐
                    BREATH ────┴─► ECHO ───────────┴─► LIMITER ─► out
```

So in TELLTALE **the keys do not play notes**: they **tune the harp**. What you hear is up to the wind, which you set
on HOME, push with **SEL** (hold it: a gust), record into the motion lanes, or leave to the gusts. A *telltale* is the
ribbon tied to a sail to show the wind; on HOME, one shows it.

## The first minute

1. Switch on: WINDOWSILL plays at once (a breeze over eight gut strings, all tuned to D). Listen: no two strings sing
   the same harmonic, and the gusts move them.
2. Press a key: the harp **retunes** to it. With a middling wind the strings gather around the note you pressed.
3. **Hold SEL**: a gust. The strings climb to higher harmonics, then settle when you let go.
4. On HOME, turn **WIND** slowly from 0 to 100: calm (silence), the low harmonics, then higher and higher ones.
   Turn **GUSTS** to 0: a steady wind, a steady chord.
5. Turn **ALGORITHM**: GUT, STEEL, GLASS, BOTTLE. **PRESETS** browses the 8 sounds. **SAVE** keeps yours in a USER slot.

## The buttons

| Button | What it does |
| --- | --- |
| **HOME** | The weather: WIND, GUSTS, TURBULENCE, DIRECTION. |
| **EDIT** | Two pages (EDIT again to go round, or turn SELECT): **STRINGS** and **HARP**. |
| **ENV** | SEL's gust: ATTACK, RELEASE, GUST (how strong); and GLIDE (how the strings slide to a new tuning). |
| **FX** | SPACE, REVERB, ECHO TIME, ECHO. |
| **LFO** | TARGET, RATE, DEPTH, SHAPE. LFO again: on / off. |
| **ARP** | Puffs of wind, string by string: PATTERN, RATE, RANGE, GATE. ARP again: on / off. |
| **SEQ** | The sequencer of tunings and the motion lanes. Hold SEQ: clear the steps. |
| **GLO** | KEY, SCALE, SCALE ON / OFF, PURE. GLO again: TEMPO, CONCERT, MIDI CH, SYNC. |
| **SEL** | **A gust**, as long as you hold it. The SEL light shows it. While recording tunings with the transport stopped: a rest. |
| **OCT− / OCT+** | The keyboard's octave (−2 .. +2): the harp's register. |
| **PLAY** | Starts and stops the SEQ and the motion lanes. |
| **REC** | Records tunings into the SEQ, and with PLAY running, knob moves into the motion lanes. Hold REC: clear the motion. |

| Encoder | |
| --- | --- |
| **SELECT** | The EDIT page: STRINGS, HARP |
| **ALGORITHM** | The strings' MATERIAL |
| **PRESETS** | The sounds: 8 factory, 8 USER |

The keys light up while you hold them; the keys whose note the harp is tuned to glow.

## HOME: the weather

<p align="center"><img src="screenshots/home.png" width="320" alt="HOME: a telltale ribbon on a stay showing the wind, eight strings drawn as the standing waves they sing, each with its harmonic under it; WIND, GUSTS, TURBULENCE, DIRECTION"></p>

The picture: on the left, **the telltale**. It hangs down in a calm and streams out flatter the more wind there is,
away from the side the wind comes from, fluttering with the gusts and the turbulence; under it, the wind in words
(CALM, LIGHT AIR, BREEZE, FRESH WIND, STRONG WIND, GALE). On the right, **the eight strings**, each drawn as the
standing wave it sings (a harmonic of 3 shows three loops), as wide as it is loud, with its harmonic under it.

- **WIND**: the mean wind. 0 is a calm: silence. Around 40% the strings sing near their 4th harmonic: the note you
  pressed. More: higher harmonics.
- **GUSTS**: now and then the wind takes a new course, a swell or a lull, and drifts to it. More GUSTS: bigger swells
  and lulls, and they come sooner.
- **TURBULENCE**: fast flutter, different on every string: the harmonics flicker and trade places.
- **DIRECTION**: which side the wind comes from. **AHEAD**: all eight strings get the same wind. From the **LEFT** or
  the **RIGHT**: the strings on that side get more, the far side less. The strings are spread across the stereo field,
  so the sound leans with the wind.

## EDIT: STRINGS

<p align="center"><img src="screenshots/strings.png" width="320" alt="EDIT STRINGS: a bar for each of the first 16 harmonics, how readily the string rings on it; MATERIAL, SUSTAIN, BRIGHT, BREATH"></p>

The picture: a bar for each of the first 16 harmonics. The taller, the more readily the string rings there. STEEL and
GLASS move the upper ones a little to the right (sharp: a stiff string's harmonics are stretched); BOTTLE has only
the odd ones.

- **MATERIAL** (also ALGORITHM): **GUT** (warm, round), **STEEL** (bright, a little stretched, rings longer),
  **GLASS** (clear, stretched, bell-like, rings longest), **BOTTLE** (a closed pipe, like blowing across a bottle:
  hollow, odd harmonics only, breathy).
- **SUSTAIN**: how long a string rings once the wind leaves it (shown for a string at A2).
- **BRIGHT**: how much the strings lose their top: darker or brighter.
- **BREATH**: the wind itself, heard: a hush of air that rises and falls with the wind.

The strings are waveguides (a delay line one period long, a loss filter, for STEEL and GLASS a stiffness filter): a
string that rings by itself. Nothing plucks them: the whirls feed them all the time.

## EDIT: HARP

<p align="center"><img src="screenshots/harp.png" width="320" alt="EDIT HARP: the ladder of harmonics 1 to 16, the allowed ones bright; for each string a red dot where its whirls are and a green ring on the harmonic it holds; TUNING, GAUGES, HARMONICS, LOCK"></p>

The picture: the ladder of harmonics, 1 to 16 (the ones the strings may take are bright). One row a string: a **red
dot** where the wind has its whirls now, a **green ring** on the harmonic it holds. Watch the dots drift with the
gusts and the rings jump.

- **TUNING**: how the eight strings share out the key you press (they stand two octaves under it):

  | TUNING | The strings |
  | --- | --- |
  | **UNISON** | all eight on the key, as a real Aeolian harp: only their thickness differs |
  | **OCTAVES** | the key in three octaves |
  | **FIFTHS** | the key and its fifth (the nearest in the scale), in several octaves |
  | **TRIAD** | the 1st, 3rd and 5th of the scale from the key, in several octaves |
  | **CHORD** | the keys you hold together share the strings (one key: unison) |

- **GAUGES**: how different the strings' thicknesses are. 0: all the same: they all sing the same harmonic (one big
  note). 100: very different: a wide chord of harmonics.
- **HARMONICS**: which harmonics a string may take: **ALL**; **PURE** (no 7th, 11th, 13th or 14th: none of the "blue"
  notes between the keys); **OPEN** (octaves and fifths only: 1, 2, 3, 4, 6, 8, 12, 16); **ODD**; **LOW** (1 to 8).
- **LOCK**: how firmly a string holds on to a harmonic. 0: the whirls drift freely through the harmonics: whistles,
  breath, a string speaking only as the wind passes its harmonic. 100: the string snaps to the nearest harmonic and
  holds it until the wind has clearly moved on (real strings do this: it is called lock-in), clean tones that jump.

## ENV: the gust

<p align="center"><img src="screenshots/env.png" width="320" alt="ENV GUST: the gust's shape, rising, held while SEL is held, falling; the gust now as a bar; ATTACK, RELEASE, GUST, GLIDE"></p>

**Hold SEL** and the wind rises (**ATTACK**), stays while you hold, and falls when you let go (**RELEASE**). **GUST**: how
strong. On top of the wind on HOME: even in a calm, a gust makes the harp sing. The picture shows the gust's shape and,
on the right, the gust now.

**GLIDE**: when the harp is retuned (a key, a SEQ step), the strings slide to their new notes, like pegs being turned:
OFF (at once) up to seconds an octave.

## FX: the space

<p align="center"><img src="screenshots/fx.png" width="320" alt="SPACE: the room and the echo; SPACE, REVERB, ECHO TIME, ECHO"></p>

**SPACE**: a room to a valley (the reverb's size and its tail). **REVERB**: how much. **ECHO TIME** (1/16 to 1/2, at the
tempo) and **ECHO**: how much, and the more, the more repeats.

## LFO

<p align="center"><img src="screenshots/lfo.png" width="320" alt="LFO ON: the wave and a dot where it is; TARGET, RATE, DEPTH, SHAPE"></p>

**TARGET**: **WIND** (a slow weather of its own), **DIRECTION** (the wind swinging side to side), **TENSION** (the
strings' pitch, half a semitone either way, as a frame warming and cooling), **BRIGHT**, **LOCK**. **RATE** 0.02–10 Hz,
**DEPTH**, **SHAPE** (SINE, TRIANGLE, SQUARE, RANDOM). LFO again: on / off. The mod wheel (CC 1) sets the depth.

## ARP: puffs of wind

<p align="center"><img src="screenshots/arp.png" width="320" alt="ARP ON: the eight strings, the one a puff is on lit, each its harmonic; PATTERN, RATE, RANGE, GATE"></p>

With the ARP on, **puffs of wind** go from string to string, in time: each puff makes its string sing clearly on a
harmonic (the one it holds, or the 2nd in a calm), whatever the wind. It runs by itself: no need to hold keys.

- **PATTERN**: UP, DOWN, UP DOWN, RANDOM, ALL (every step a puff on all eight).
- **RATE**: 1/4 to 1/32, at the tempo (or the MIDI clock).
- **RANGE**: 1 to 3 octaves: each pass over the strings, the puffs go an octave higher (the harmonic doubled).
- **GATE**: how long a puff lasts.

## SEQ and the motion lanes

<p align="center"><img src="screenshots/seq.png" width="320" alt="SEQ: the tunings as steps and a motion lane under them; RATE, GATE, LENGTH, MOTION"></p>

**REC** with the transport stopped, then keys: **tunings**, one step each (**SEL**: a rest, the harp stays as it was).
**PLAY**: every step retunes the harp. RATE (1/8, 1/16, 1/32), GATE, LENGTH (1–32), MOTION.

With PLAY running and REC on, every knob you turn is recorded into one of **4 motion lanes** and played back on every
pass: **record a weather** (WIND, GUSTS, DIRECTION...) and it comes back every bar. MOTION: OFF, HALF, AS RECORDED,
DOUBLE, BACKWARDS. Hold REC: clear the motion. The SEQ and the motion are not saved with the sound.

## GLO

<p align="center"><img src="screenshots/glo.png" width="320" alt="GLO: the key and the scale on a keyboard, PURE lit; KEY, SCALE, SCALE ON, PURE"> <img src="screenshots/glo2.png" width="320" alt="GLO 2: TEMPO, CONCERT, MIDI CH, SYNC"></p>

- **KEY**, **SCALE** (48 scales): ON, a key tunes the harp to the nearest note of the scale; **OFF**, to exactly the
  key you press. The harmonics the wind finds are always the strings' own, always pure.
- **PURE**: the strings tuned in pure intervals to the key (where the scale has no cents of its own): with TRIAD,
  FIFTHS or CHORD, the harmonics of different strings meet exactly, without beating.
- GLO 2: **TEMPO**, **CONCERT** (the whole harp ±50 cents), **MIDI CH**, **SYNC** (AUTO follows a MIDI clock).

## The sounds

| | |
| --- | --- |
| **WINDOWSILL** | Gut strings in unison, a breeze with gusts: the harp in the window. |
| **PYLON** | Steel, a strong steady wind, little lock: the singing of wires and power lines. |
| **LIGHTHOUSE** | Glass in octaves, octaves-and-fifths harmonics, locked hard, big gusts, an echo. |
| **BOTTLE BAY** | Bottles in fifths, odd harmonics, breathy, turbulent. |
| **MOORLAND** | Gut in fifths, pure harmonics, the LFO slowly raising and lowering the wind. |
| **SPINDRIFT** | Glass on a triad, the ARP puffing up and down the strings, an echo. |
| **DOLDRUMS** | Almost no wind, long sustain, low harmonics, a vast space: it wakes with the gusts. |
| **SQUALL LINE** | Steel on a triad, a turbulent gusty wind swinging from side to side (LFO on DIRECTION). |

## Safe for your ears

The output goes through a DC blocker, a peak limiter and a soft ceiling at about −6 dB. The sound check
(`tests/sound_check.py`) plays everything turned up at once, SEL's gust too: the peak stays under the ceiling. The HOME
light comes on while the limiter is pulling hard.

## MIDI

Notes in (on MIDI CH) tune the harp, as the keys do; the keys go out. **CC 1** (mod wheel): LFO depth. **CC 20**: WIND.
**CC 21**: GUSTS. **CC 22**: DIRECTION. **CC 80**: a gust (64 and up: blowing). CC 7: the volume. Program change: the
sound. Clock in: the tempo and the transport (SYNC AUTO).
