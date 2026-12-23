"""Bonded Steeds - own call whistle, synthesised from scratch (no third-party audio): short rising note,
then a long falling note, like a rider's two-tone recall whistle. 44.1 kHz mono 16-bit PCM."""
import numpy as np, wave, os
SR = 44100
rng = np.random.default_rng(7)
def note(f0, f1, dur, vib=5.5, vdepth=25.0, curve=1.0):
    t = np.arange(int(SR * dur)) / SR
    x = (t / dur) ** curve
    f = f0 + (f1 - f0) * x + vdepth * np.sin(2 * np.pi * vib * t) * np.clip(t / 0.15, 0, 1)
    ph = 2 * np.pi * np.cumsum(f) / SR
    tone = np.sin(ph) + 0.12 * np.sin(2 * ph) + 0.04 * np.sin(3 * ph)
    # breath: noise shaped around the pitch
    n = rng.standard_normal(len(t)); n = np.convolve(n, np.ones(6) / 6, 'same')
    breath = 0.10 * n * np.sin(ph * 0.5 + 1.0) ** 2
    env = np.minimum(1, t / 0.025) * np.minimum(1, (dur - t) / 0.09) ** 1.5
    env *= 0.85 + 0.15 * np.sin(np.pi * x)
    return (tone + breath) * env
gap = np.zeros(int(SR * 0.07))
sig = np.concatenate([note(1650, 2450, 0.30, curve=0.6), gap, note(2550, 1900, 0.62, curve=1.4), np.zeros(int(SR * 0.15))])
sig = sig / np.max(np.abs(sig)) * 0.7
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'assets', 'Sound', 'FX', 'BondedSteeds', 'BS_Whistle.wav')
with wave.open(out, 'wb') as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((sig * 32767).astype('<i2').tobytes())
print(os.path.abspath(out), len(sig) / SR, 's')
