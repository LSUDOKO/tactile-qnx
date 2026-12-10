#!/usr/bin/env python3
"""
Soundtrack for the Tactile film, synthesised from scratch with numpy: no
samples, no third-party music. Reads plan.json (tempo, sections, placed
sounds) and writes music.wav, sfx.wav and mix.wav (48 kHz stereo).

    python3 docs/film/make_audio.py docs/film/sound-plan.json out_dir
"""
import json
import sys
import wave

import numpy as np

SR = 48000
rng = np.random.default_rng(7)


def t_axis(n):
    return np.arange(n) / SR


def env_exp(n, decay):
    return np.exp(-t_axis(n) / decay)


def lowpass(x, cutoff):
    """One-pole low-pass, applied twice (12 dB/octave)."""
    a = np.exp(-2 * np.pi * cutoff / SR)
    y = np.empty_like(x)
    for _ in range(2):
        acc = 0.0
        for i in range(len(x)):
            acc = (1 - a) * x[i] + a * acc
            y[i] = acc
        x = y.copy()
    return y


def lowpass_fast(x, cutoff):
    """Same filter through an FFT, for long buffers."""
    spec = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1 / SR)
    spec *= 1 / (1 + (f / cutoff) ** 2)
    return np.fft.irfft(spec, len(x))


def highpass_fast(x, cutoff):
    spec = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1 / SR)
    spec *= (f / cutoff) ** 2 / (1 + (f / cutoff) ** 2)
    return np.fft.irfft(spec, len(x))


def note(midi):
    return 440.0 * 2 ** ((midi - 69) / 12)


def place(buf, sig, t, gain=1.0, pan=0.0):
    """Add mono `sig` into stereo `buf` at time t (seconds); pan -1 left .. 1 right."""
    i = int(round(t * SR))
    if i >= buf.shape[0] or i + len(sig) <= 0:
        return
    if i < 0:
        sig, i = sig[-i:], 0
    n = min(len(sig), buf.shape[0] - i)
    left = np.cos((pan + 1) * np.pi / 4)
    right = np.sin((pan + 1) * np.pi / 4)
    buf[i:i + n, 0] += sig[:n] * gain * left
    buf[i:i + n, 1] += sig[:n] * gain * right


# ---- instruments ----

def kick():
    n = int(0.32 * SR)
    t = t_axis(n)
    f = 46 + 90 * np.exp(-t / 0.028)
    return np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t / 0.11) * np.minimum(1, t / 0.002)


def hat():
    n = int(0.05 * SR)
    return highpass_fast(rng.standard_normal(n), 7000) * env_exp(n, 0.012) * 0.5


def pluck(midi, length=0.5, bright=1.0):
    n = int(length * SR)
    t = t_axis(n)
    f = note(midi)
    s = np.sin(2 * np.pi * f * t) + 0.35 * bright * np.sin(2 * np.pi * 2 * f * t) * np.exp(-t / 0.06)
    s += 0.12 * bright * np.sin(2 * np.pi * 3 * f * t) * np.exp(-t / 0.03)
    return s * np.exp(-t / (length * 0.32)) * np.minimum(1, t / 0.003)


def bass(midi, length):
    n = int(length * SR)
    t = t_axis(n)
    f = note(midi)
    s = np.sin(2 * np.pi * f * t) + 0.25 * np.sin(2 * np.pi * 2 * f * t)
    e = np.minimum(1, t / 0.01) * np.exp(-t / (length * 0.6))
    return s * e


def pad(midis, length):
    n = int(length * SR)
    t = t_axis(n)
    s = np.zeros(n)
    for m in midis:
        f = note(m)
        for det in (-0.006, 0.0, 0.007):
            ph = rng.uniform(0, 2 * np.pi)
            s += np.sin(2 * np.pi * f * (1 + det) * t + ph)
            s += 0.3 * np.sin(2 * np.pi * 2 * f * (1 + det) * t + ph)
    att, rel = 0.5, 0.9
    e = np.minimum(1, t / att) * np.minimum(1, (length - t) / rel).clip(0, 1)
    return lowpass_fast(s, 1800) * e / (3 * len(midis))


def tap(midi):
    """A finger landing: a short soft blip with a little click."""
    n = int(0.22 * SR)
    t = t_axis(n)
    f = note(midi)
    s = np.sin(2 * np.pi * f * t) * np.exp(-t / 0.05) + 0.4 * np.sin(2 * np.pi * 2.01 * f * t) * np.exp(-t / 0.02)
    click = highpass_fast(rng.standard_normal(n), 3000) * np.exp(-t / 0.002) * 0.25
    return (s + click) * np.minimum(1, t / 0.001)


def whoosh(length=0.45, rising=True):
    n = int(length * SR)
    t = t_axis(n)
    x = rng.standard_normal(n)
    spec = np.fft.rfft(x)
    f = np.fft.rfftfreq(n, 1 / SR)
    out = np.zeros(n)
    # eight overlapping band-passed slices, each centred higher: a moving filter without a loop per sample
    for k in range(8):
        pos = (k + 0.5) / 8
        centre = 300 * (12 ** (pos if rising else 1 - pos))
        band = np.exp(-0.5 * ((np.log(f + 1) - np.log(centre)) / 0.35) ** 2)
        slice_ = np.fft.irfft(spec * band, n)
        out += slice_ * np.exp(-0.5 * ((t / length - pos) / 0.16) ** 2)
    e = np.sin(np.pi * t / length) ** 1.5
    return out * e / (np.abs(out).max() + 1e-9)


def thud():
    n = int(0.6 * SR)
    t = t_axis(n)
    f = 38 + 60 * np.exp(-t / 0.05)
    s = np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t / 0.2)
    s += lowpass_fast(rng.standard_normal(n), 400) * np.exp(-t / 0.05) * 0.5
    return s * np.minimum(1, t / 0.002)


def chime(midi=84):
    n = int(1.1 * SR)
    t = t_axis(n)
    s = sum(np.sin(2 * np.pi * note(midi + k) * t) * a for k, a in ((0, 1), (7, .5), (12, .35), (19, .15)))
    return s * np.exp(-t / 0.35) * np.minimum(1, t / 0.002) / 2


# A minor / C major: one chord per bar
CHORDS = [
    ([57, 60, 64, 67], 45),   # Am7
    ([53, 57, 60, 64], 41),   # Fmaj7
    ([48, 55, 60, 64], 36),   # C
    ([55, 59, 62, 66], 43),   # G(maj7-ish)
]
ARP = [69, 72, 76, 79, 76, 72, 81, 76]      # eighth notes over each bar
SCALE = [57, 60, 62, 64, 67, 69, 72, 74, 76, 79, 81, 84]  # A minor pentatonic, for finger taps


def main():
    plan = json.load(open(sys.argv[1]))
    out = sys.argv[2]
    dur = plan["duration"]
    beat = 60 / plan["bpm"]
    bar = 4 * beat
    n = int(dur * SR)
    music = np.zeros((n, 2))
    k, h = kick(), hat()

    def layers_at(b):
        for s in plan["sections"]:
            if s["from_bar"] <= b < s["to_bar"]:
                return set(s["layers"]), s.get("gain", 1.0)
        return set(), 1.0

    off = plan.get("offset", 0.0)          # seconds; shifts the bar grid so a bar line meets a cut
    nbars = int(np.ceil((dur - off) / bar)) + 1
    for b in range(nbars):
        t0 = b * bar + off
        layers, g = layers_at(b)
        chord, root = CHORDS[b % 4]
        if "pad" in layers:
            place(music, pad(chord, bar + 0.8), t0 - 0.05, 0.55 * g)
        if "bass" in layers:
            for q, m in ((0, root), (1.5, root), (2.5, root + 12), (3, root)):
                place(music, bass(m, beat * 0.9), t0 + q * beat, 0.5 * g)
        if "kick" in layers:
            for q in (0, 1, 2, 3):
                place(music, k, t0 + q * beat, 0.62 * g)
        if "hat" in layers:
            for q in range(8):
                place(music, h, t0 + (q + 0.5) * beat / 2 if "swing" in layers else t0 + q * beat / 2 + beat / 4,
                      (0.22 if q % 2 else 0.14) * g, pan=0.25)
        if "arp" in layers:
            for q in range(8):
                m = ARP[q] + (chord[0] - 57)
                p = pluck(m, 0.55)
                place(music, p, t0 + q * beat / 2, 0.2 * g, pan=-0.35 if q % 2 else 0.35)
                place(music, p, t0 + q * beat / 2 + beat * 0.75, 0.07 * g, pan=0.35 if q % 2 else -0.35)   # echo
        if "arp_lo" in layers:
            for q in (0, 3, 6):
                place(music, pluck(ARP[q] - 12 + (chord[0] - 57), 0.8, bright=0.5), t0 + q * beat / 2, 0.2 * g)

    # duck the low end of the pad under the kick a little (side-chain feel) by enveloping the whole bed
    env = np.ones(n)
    for b in range(nbars):
        layers, _ = layers_at(b)
        if "kick" in layers:
            for q in range(4):
                i = int((b * bar + off + q * beat) * SR)
                m = int(0.22 * SR)
                if 0 <= i and i + m < n:
                    env[i:i + m] *= 1 - 0.28 * np.exp(-t_axis(m) / 0.07)
    music *= env[:, None]
    # mutes: [start, end] seconds of silence with 30 ms ramps (the breath before a hit)
    for a, b_ in plan.get("mutes", []):
        i, j = int(a * SR), int(b_ * SR)
        r = int(0.03 * SR)
        music[i:j] *= 0.1                              # a breath, not digital silence
        music[max(0, i - r):i] *= np.linspace(1, 0.1, min(r, i))[:, None]
        music[j:j + r] *= np.linspace(0.1, 1, r)[:len(music[j:j + r]), None]
    # fade the very start and end
    f = int(0.4 * SR)
    music[:f] *= np.linspace(0, 1, f)[:, None]
    fo = int(plan.get("fade_out", 1.2) * SR)
    music[-fo:] *= np.linspace(1, 0, fo)[:, None]

    sfx = np.zeros((n, 2))
    for e in plan.get("sfx", []):
        kind, t, g, pan = e["kind"], e["t"], e.get("gain", 1.0), e.get("pan", 0.0)
        if kind == "tap":
            place(sfx, tap(SCALE[e.get("finger", 0) % len(SCALE)] + 12), t, 0.5 * g, pan)
        elif kind == "whoosh":
            sig = whoosh(e.get("len", 0.45), e.get("rising", True))
            place(sfx, sig, t - e.get("len", 0.45) * 0.55, 0.42 * g, pan)
        elif kind == "thud":
            place(sfx, thud(), t, 0.9 * g, pan)
        elif kind == "chime":
            place(sfx, chime(e.get("note", 84)), t, 0.32 * g, pan)
        elif kind == "tick":
            place(sfx, hat(), t, 0.5 * g, pan)

    def save(name, x):
        peak = np.abs(x).max()
        if peak > 0.98:
            x = x * (0.98 / peak)
        pcm = (x * 32767).astype(np.int16)
        with wave.open(f"{out}/{name}", "wb") as w:
            w.setnchannels(2)
            w.setsampwidth(2)
            w.setframerate(SR)
            w.writeframes(pcm.tobytes())

    save("music.wav", music)
    save("sfx.wav", sfx)
    save("mix.wav", music * plan.get("music_gain", 0.8) + sfx)
    print(f"wrote music.wav, sfx.wav, mix.wav ({dur:.1f} s, {plan['bpm']} bpm, {nbars} bars)")


if __name__ == "__main__":
    main()
