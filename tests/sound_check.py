#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""TELLTALE's sound check: the firmware on the computer (the host build), driven through the FM-1's panel.

  python3 tests/sound_check.py

  TUNING    the harp in UNISON, every string the same GAUGE, LOCK 100, a steady wind on the 4th harmonic, no breath,
            the scale and PURE off: the 4th harmonic of strings two octaves under a key is that key. So each key must
            sound as itself, in cents
  HARMONIC  the same, the wind on the 2nd, then the 3rd harmonic: the harp's note an octave, then an octave and a fifth
            above its strings
  CALM      no wind, no gusts: the harp is silent. A gust (SEL held) makes it sing; let go, it falls quiet again
  SOUNDS    every factory sound: a few tunings. LEVEL (RMS while it plays), PEAK, DC
  WORST     everything up: the wind, the gusts, the turbulence, SEL's gust, STEEL ringing longest, the space, the echo,
            the puffs of the ARP, the LFO on the wind
A scenario FAILS when PEAK > 17500 (the soft ceiling sits at 16000), the DC > 300, a pitch is off by more than 5 cents,
a sound is silent, or the calm is not silent. The WAVs: build/host/check/."""
import array
import math
import subprocess
import sys
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build/host/check"
BIN = OUT / "dinghy"
FS = 44100

OCT_DN, OCT_UP, FX, SEL, ENV, LFO, EDIT, GLO, HOME, SAVE, ARP, SEQ, PLAY, REC = range(14)
E_SEL, E_ALG, K1, K2, K3, K4, E_PRE = range(7)
FACTORY = ["WINDOWSILL", "PYLON", "LIGHTHOUSE", "BOTTLE BAY", "MOORLAND", "SPINDRIFT", "DOLDRUMS", "SQUALL LINE"]
fails = []


def build():
    OUT.mkdir(parents=True, exist_ok=True)
    subprocess.run(["cc", "-O2", "-Wall", "-Wno-unused-function", "-DDINGHY_HOST", '-DAPP_VER="check"',
                    "-Ifirmware/hal", "-Ifirmware/src", "-Ifirmware/gen", "-o", str(BIN), "firmware/src/dinghy.c"],
                   cwd=ROOT, check=True)


def run(name, lines, end):
    script = OUT / f"{name}.txt"
    script.write_text("\n".join(lines + [f"{end} end"]) + "\n")
    subprocess.run([str(BIN), str(OUT / name), str(script)], cwd=ROOT, check=True, capture_output=True, text=True)
    with wave.open(str(OUT / f"{name}.wav")) as w:
        a = array.array("h", w.readframes(w.getnframes()))
    return [(a[i] + a[i + 1]) // 2 for i in range(0, len(a), 2)]


def rms(x):
    return math.sqrt(sum(v * v for v in x) / len(x)) if x else 0.0


def seg(a, t0, t1):
    return a[int(t0 * FS):int(t1 * FS)]


def freq(x, f_guess):
    """The frequency near f_guess: the autocorrelation's peak around its period, interpolated."""
    n = len(x)
    p0 = FS / f_guess

    def ac(lag):
        return sum(x[i] * x[i + lag] for i in range(0, n - lag))
    lo, hi = int(p0 * 0.94), int(p0 * 1.06) + 2
    vals = {lag: ac(lag) for lag in range(lo - 1, hi + 2)}
    best = max(range(lo, hi + 1), key=lambda k: vals[k])
    a, b, c = vals[best - 1], vals[best], vals[best + 1]
    d = (a - c) / (2 * (a - 2 * b + c)) if a - 2 * b + c else 0.0
    return FS / (best + d)


def cents(f, midi):
    return 1200 * math.log2(f / (440 * 2 ** ((midi - 69) / 12))) if f > 0 else 9999.0


def check(ok, what):
    print(("  ok    " if ok else "  FAIL  ") + what)
    if not ok:
        fails.append(what)


# a steady harp: WIND 40% (the 4th harmonic), no gusts, no turbulence; no breath; one gauge, LOCK 100; no reverb; the
# scale and PURE off
STEADY = [f"100 enc {K1} 0", f"150 enc {K2} -50", f"200 enc {K3} -50",
          "250 btn 6", f"300 enc {K4} -50",
          "350 btn 6", f"400 enc {K2} -50", f"450 enc {K4} 50",
          "500 btn 2", f"550 enc {K2} -50",
          "600 btn 7", f"650 enc {K3} -1", f"700 enc {K4} -1", "750 btn 8"]


def tuning():
    print("TUNING")
    lines, t = list(STEADY), 1000
    keys = [0, 4, 7, 9, 12, 16, 19, 23, 26]
    for k in keys:
        lines += [f"{t} keys {1 << k}", f"{t + 200} keys 0"]
        t += 1800
    a = run("tuning", lines, t + 200)
    worst = 0.0
    for i, k in enumerate(keys):
        t0 = 1.0 + i * 1.8
        midi = 53 + k
        f = freq(seg(a, t0 + 1.1, t0 + 1.6), 440 * 2 ** ((midi - 69) / 12))
        c = cents(f, midi)
        worst = max(worst, abs(c))
        if abs(c) > 5:
            print(f"    key {k}: {c:+.1f} cents")
    check(worst <= 5, f"9 keys F3..G5, on the 4th harmonic, within {worst:.1f} cents of the key")


def harmonic():
    print("HARMONIC")
    for wind, h, name in ((-10, 2, "an octave"), (-5, 3, "an octave and a fifth")):
        lines = [ln.replace(f"enc {K1} 0", f"enc {K1} {wind}") for ln in STEADY]
        lines += [f"1000 keys {1 << 9}", "1200 keys 0"]
        a = run(f"harm{h}", lines, 3000)
        midi = 53 + 9 - 24                      # the strings: two octaves under D4
        want = 440 * 2 ** ((midi - 69) / 12) * h
        f = freq(seg(a, 2.2, 2.8), want)
        c = 1200 * math.log2(f / want)
        check(abs(c) <= 5, f"the wind on the {h}{'nd' if h == 2 else 'rd'} harmonic: {f:.1f} Hz, {name} above the "
              f"strings ({c:+.1f} cents)")


def calm():
    print("CALM")
    lines = [f"100 enc {K1} -50", f"150 enc {K2} -50", f"200 enc {K3} -50", "1000 keys 512", "1200 keys 0",
             "4000 btndown 3", "6000 btnup 3"]
    a = run("calm", lines, 11000)
    still, gust, after = rms(seg(a, 2.5, 3.9)), rms(seg(a, 5.0, 6.0)), rms(seg(a, 10.0, 10.9))
    check(still < 40 and gust > 600 and after < 120,
          f"no wind: silence (RMS {still:.0f}); SEL held, a gust: it sings (RMS {gust:.0f}); let go: quiet again "
          f"(RMS {after:.0f})")


def measure(name, a, t0, t1):
    s = seg(a, t0, t1)
    lev, peak, dc = rms(s), max(abs(v) for v in a), sum(s) / max(1, len(s))
    ok = peak <= 17500 and abs(dc) <= 300 and lev > 300
    check(ok, f"{name:12s} LEVEL {lev:6.0f}  PEAK {peak:6d}  DC {dc:+5.0f}")


def sounds():
    print("SOUNDS")
    tunings = [0x200, 0x10, 0x200 | 0x4000 | 0x10000, 0x80]
    for i, name in enumerate(FACTORY):
        lines = [f"100 enc {E_PRE} {i}"] if i else []
        t = 1500
        for k in tunings:
            lines += [f"{t} keys {k}", f"{t + 300} keys 0"]
            t += 2500
        a = run(f"sound{i}", lines, t + 500)
        measure(name, a, 1.5, t / 1000)


def worst():
    print("WORST")
    lines = [f"100 enc {K1} 50", f"150 enc {K2} 50", f"200 enc {K3} 50",
             "250 btn 6", f"300 enc {E_ALG} 1", f"350 enc {K2} 50", f"400 enc {K3} 50", f"450 enc {K4} 50",
             "500 btn 6", f"550 enc {K2} 50", f"600 enc {K4} 50",
             "650 btn 4", f"700 enc {K1} -50", f"750 enc {K3} 50",
             "800 btn 2", f"850 enc {K1} 50", f"900 enc {K2} 50", f"950 enc {K4} 50",
             "1000 btn 5", "1050 btn 5", f"1100 enc {K3} 50",
             "1200 btn 10", "1250 btn 10", f"1300 enc {K2} 6",
             "1500 keys 0x2284A0", "2000 keys 0", "2500 btndown 3", "8500 btnup 3"]
    a = run("worst", lines, 10000)
    measure("EVERYTHING", a, 2.0, 9.0)


build()
tuning()
harmonic()
calm()
sounds()
worst()
print("\n" + ("ALL PASSED" if not fails else f"{len(fails)} FAILED"))
sys.exit(1 if fails else 0)
