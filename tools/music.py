"""Marble Mayhem background loop (v2). Usage: python music.py out.wav  (needs numpy); tools/gen_sounds.py imports it

Tempo, swing, melody contour and song order come from Causeburn's voice
recording (2026-12-22). Chords, bass, arpeggio and harmony lines are added.
Times are in ticks: 3 per beat (swung eighths), 12 per bar.
"""
import sys, wave
import numpy as np

SR = 44100
BPM = 105                      # v2: eased down from the recording's ~121
TICK = SR * 60 // BPM // 3     # a whole number of samples, so the loop is exact

# --- sung melody: (tick, length, midi), written at the pitch it was sung ---
A = [(0, 4, 45), (5, 1, 42), (6, 4, 40), (11, 1, 42),
     (12, 4, 38), (17, 4, 40), (21, 2, 40), (23, 1, 42)]
B = [(0, 2, 45), (2, 2, 47), (5, 4, 50), (9, 3, 38),
     (12, 3, 45), (15, 3, 52), (18, 4, 50)]
C = [(0, 3, 52), (3, 3, 52), (6, 2, 50), (9, 3, 47),
     (12, 2, 42), (14, 1, 43), (15, 2, 45), (17, 3, 47), (20, 2, 40), (23, 1, 42)]
# added: small echo-like answer in the gap at the end of the B riff
B_ANSWER = [(21, 1, 45), (22, 1, 47), (23, 1, 50)]

CH = {'D': (38, 42, 45), 'Bm': (35, 38, 42), 'G': (31, 35, 38),
      'A': (33, 37, 40), 'Em': (28, 31, 35)}
# two-bar sections: melody, four half-bar chords, options
SONG = [
    (A, 'D D G A', ''), (A, 'Bm Bm G A', ''),
    (A, 'D D G A', 'h'), (A, 'Bm Bm G A', 'h'),
    (B, 'D D A G', ''), (B, 'Bm Bm A G', 'a'), (B, 'D D A G', 'ah'),
    (C, 'Em Em D A', 'b'),
    (A, 'D D G A', 'h'), (A, 'Bm Bm Em A', 'h'),
]
TOTAL = len(SONG) * 24 * TICK
SCALE = [2, 4, 6, 7, 9, 11, 1]              # D major pitch classes


def third_below(m):
    n = m - 3
    return n if n % 12 in SCALE else n - 1


def tone(midi, ticks, duty=None, bright=5000, vib=0.0, att=.006, rel=.05, decay=1.2, sustain=.55):
    """Band-limited pulse wave (duty) or triangle (duty None), softly rounded off."""
    f = 440 * 2 ** ((midi - 69) / 12)
    hold = ticks * TICK / SR
    n = int((hold + rel) * SR)
    t = np.arange(n) / SR
    depth = vib * np.clip((t - .18) / .2, 0, 1)
    ph = np.cumsum(f * 2 ** (depth * np.sin(2 * np.pi * 5.2 * t) / 12)) / SR
    x = np.zeros(n)
    for k in range(1, int(min(12000, bright * 3) / f) + 1):
        if duty is None:
            if k % 2 == 0:
                continue
            a = 8 / np.pi ** 2 / k ** 2 * (-1) ** ((k - 1) // 2)
        else:
            a = 2 / np.pi / k * np.sin(np.pi * k * duty)
        x += a / (1 + (k * f / bright) ** 2) * np.sin(2 * np.pi * k * ph)
    env = np.minimum(t / att, 1) * (sustain + (1 - sustain) * np.exp(-t * decay * 4))
    env *= np.clip((hold + rel - t) / rel, 0, 1)
    return x * env


def add(buf, tick, x, gain):
    """Mix in at a tick; tails past the end wrap to the start, so the loop has no seam."""
    i = (int(tick * TICK) + np.arange(len(x))) % TOTAL
    buf[i] += gain * x


def noise(n, lo, hi, seed):
    s = np.fft.rfft(np.random.default_rng(seed).standard_normal(n))
    f = np.fft.rfftfreq(n, 1 / SR)
    s *= 1 / (1 + (lo / np.maximum(f, 1)) ** 4) / (1 + (f / hi) ** 4)
    x = np.fft.irfft(s, n)
    return x / np.abs(x).max()


def render():
    lead, harm, arp, bass, drum = (np.zeros(TOTAL) for _ in range(5))
    t = np.arange(int(.16 * SR)) / SR
    kick = np.sin(2 * np.pi * np.cumsum(48 + 70 * np.exp(-t * 40)) / SR) * np.exp(-t * 22) * np.clip((.16 - t) / .02, 0, 1)
    t = np.arange(int(.14 * SR)) / SR
    snare = noise(len(t), 1200, 3800, 1) * np.exp(-t * 32) * np.minimum(t / .005, 1)
    t = np.arange(int(.05 * SR)) / SR
    hat = noise(len(t), 6000, 10000, 2) * np.exp(-t * 90) * np.minimum(t / .001, 1)

    for s, (mel, chords, opt) in enumerate(SONG):
        o = s * 24
        notes = mel + (B_ANSWER if 'a' in opt else [])
        for tk, ln, m in notes:
            quiet = .55 if (tk, ln, m) in B_ANSWER else 1
            add(lead, o + tk, tone(m + 24, ln * .97, .25, 2300, vib=.10, att=.016, rel=.12, decay=.8), .30 * quiet)
            if 'h' in opt and quiet == 1:
                add(harm, o + tk, tone(third_below(m) + 24, ln * .97, .5, 1500, att=.025, rel=.14, decay=.8), .11)
        for h, c in enumerate(chords.split()):
            root, *_ = CH[c]
            b = o + h * 6
            low = root if root >= 33 else root + 12
            add(bass, b, tone(low, 4.4, bright=1500, att=.012, rel=.12), .46)
            add(bass, b + 5, tone(low + (7 if h % 2 else 12), .8, bright=1500, att=.012, rel=.08), .24)
            tones = [n + 24 for n in CH[c]] + [CH[c][0] + 36]
            for k in range(6):
                add(arp, b + k, tone(tones[[0, 1, 2, 3, 2, 1][k]], 1.2, .25, 1500, att=.012, rel=.15, decay=2, sustain=.25), .085)
        brk = 'b' in opt
        for beat in range(8):
            tk = o + beat * 3
            if beat % 2 == 0:
                add(drum, tk, kick, .42 if not brk else .28)
            elif not brk:
                add(drum, tk, snare, .19)      # the "ts" on beats 2 and 4
            add(drum, tk + 2, hat, .04)
            if not brk:
                add(drum, tk, hat, .02)

    # dotted echo on the lead only; np.roll keeps it circular
    echo = sum(g * np.roll(lead, d * TICK) for g, d in ((.30, 2), (.16, 4), (.08, 6)))
    echo2 = sum(g * np.roll(lead, d * TICK) for g, d in ((.25, 3), (.14, 5), (.06, 7)))
    L = lead + .75 * harm + 1.15 * arp + bass + drum + echo
    R = lead + 1.15 * harm + .75 * arp + bass + drum + echo2
    x = np.stack([L, R], 1)
    x -= x.mean(0)
    return x * (.60 / np.abs(x).max())


if __name__ == '__main__':
    x = render()
    with wave.open(sys.argv[1], 'wb') as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((x * 32767).round().astype('<i2').tobytes())
    print(f'{len(x) / SR:.2f}s, {len(x)} samples')
