"""Synthesise the game's sounds into WAV files (wave D, D3). Numpy only, nothing downloaded.

Run it with the project's venv (the editor's Python has no numpy; ``import_audio_sounds.py``
starts this script that way)::

    .venv\\Scripts\\python.exe ue\\PoolToolUE\\Scripts\\audio\\synth_sounds.py --out <folder>

It writes one 16 bit, 44.1 kHz, mono WAV per sound (mono, so Unreal can place it in the
room) and ``manifest.json`` beside them: for each sound its length, peak and RMS level,
so a build can check what it made. The same seed gives the same bytes.

What each sound is made of (all synthesised, see the functions):

BallBall    Two hard resin balls: a 0.3 ms noise transient (the contact), four damped
            sine modes at 1.4, 2.9, 4.8 and 7.2 kHz with decays of 15 to 4 ms (the
            ringing of the sphere), and a low 600 Hz "knock" (12 ms) for body. 120 ms.
Cushion     A ball into rubber on slate and wood: damped sines at 95 and 160 Hz (35 ms),
            a low-passed noise burst (900 Hz, 20 ms) and a very quiet click on top. 220 ms.
CueStrike   The leather tip on resin: modes at 1.1 and 2.2 kHz (9 ms), a 3.5 kHz tick
            (3 ms), a 1 ms noise transient and a 330 Hz body (14 ms). 140 ms.
PocketDrop  A ball dropping over the pocket's edge into the net: low-passed noise (1.2 kHz)
            with a 10 ms attack and 110 ms decay, a sine sweep falling from 900 to 420 Hz
            (the ball running down the leather) and three small clicks. 320 ms.
PocketBottom The ball on the pocket's bottom: 140 and 260 Hz knocks (40 ms) and two
            smaller bounces, 70 and 150 ms later (0.4 and 0.2 of the level). 380 ms.
ClothLand   A ball landing on the cloth after a jump: a 110 Hz thump (30 ms), low-passed
            noise (500 Hz, 15 ms), quiet. 160 ms.
RollLoop    The ball rolling: noise shaped in the frequency domain (rising from 40 Hz,
            falling above 700 Hz) with random phases, so it is periodic by construction
            and loops without a seam, a 3 Hz amplitude wobble (the ball's turn) and a
            faint 85 Hz hum. 2 s, to be played quietly.
"""

from __future__ import annotations

import argparse
import json
import wave
from pathlib import Path

import numpy as np

RATE = 44100
SEED = 20261128


def time_axis(seconds: float) -> np.ndarray:
    return np.arange(int(round(seconds * RATE))) / RATE


def mode(t: np.ndarray, freq: float, decay: float, amp: float = 1.0, phase: float = 0.0) -> np.ndarray:
    """A damped sine: ``decay`` is the time constant in seconds."""
    return amp * np.exp(-t / decay) * np.sin(2.0 * np.pi * freq * t + phase)


def lowpass(x: np.ndarray, cutoff: float) -> np.ndarray:
    """One-pole low pass (zero-phase enough for noise: run forward only)."""
    a = np.exp(-2.0 * np.pi * cutoff / RATE)
    out = np.empty_like(x)
    state = 0.0
    for i, v in enumerate(x):
        state = (1.0 - a) * v + a * state
        out[i] = state
    return out


def highpass(x: np.ndarray, cutoff: float) -> np.ndarray:
    return x - lowpass(x, cutoff)


def burst(t: np.ndarray, decay: float, rng: np.random.Generator, low: float | None = None, high: float | None = None) -> np.ndarray:
    """Exponentially decaying white noise, optionally band limited."""
    noise = rng.standard_normal(len(t))
    if low is not None:
        noise = lowpass(noise, low)
    if high is not None:
        noise = highpass(noise, high)
    return noise * np.exp(-t / decay)


def shift(x: np.ndarray, seconds: float, length: int) -> np.ndarray:
    out = np.zeros(length)
    start = int(round(seconds * RATE))
    if start < length:
        n = min(len(x), length - start)
        out[start : start + n] = x[:n]
    return out


def fade_out(x: np.ndarray, seconds: float = 0.01) -> np.ndarray:
    n = min(len(x), int(seconds * RATE))
    x = x.copy()
    x[-n:] *= np.linspace(1.0, 0.0, n)
    x[:12] *= np.linspace(0.0, 1.0, 12)  # 0.3 ms in: the first sample is not a step (a click on playback)
    return x


def normalise(x: np.ndarray, peak: float) -> np.ndarray:
    return x * (peak / np.max(np.abs(x)))


def ball_ball(rng: np.random.Generator) -> np.ndarray:
    t = time_axis(0.12)
    x = 0.9 * burst(t, 0.0003, rng, high=2000.0)
    x += mode(t, 1400.0, 0.015, 0.35) + mode(t, 2900.0, 0.010, 0.7)
    x += mode(t, 4800.0, 0.006, 0.5) + mode(t, 7200.0, 0.004, 0.25)
    x += mode(t, 600.0, 0.012, 0.45)
    return normalise(fade_out(x), 0.9)


def cushion(rng: np.random.Generator) -> np.ndarray:
    t = time_axis(0.22)
    x = mode(t, 95.0, 0.035, 1.0) + mode(t, 160.0, 0.035, 0.6)
    x += 0.5 * burst(t, 0.020, rng, low=900.0)
    x += 0.08 * burst(t, 0.002, rng, high=3000.0)
    return normalise(fade_out(x, 0.02), 0.9)


def cue_strike(rng: np.random.Generator) -> np.ndarray:
    t = time_axis(0.14)
    x = 0.6 * burst(t, 0.001, rng, high=1500.0)
    x += mode(t, 1100.0, 0.009, 0.8) + mode(t, 2200.0, 0.009, 0.5)
    x += mode(t, 3500.0, 0.003, 0.4) + mode(t, 330.0, 0.014, 0.6)
    return normalise(fade_out(x), 0.9)


def pocket_drop(rng: np.random.Generator) -> np.ndarray:
    length = int(0.32 * RATE)
    t = time_axis(0.32)
    envelope = np.minimum(t / 0.010, 1.0) * np.exp(-t / 0.110)
    x = 0.8 * lowpass(rng.standard_normal(length), 1200.0) * envelope
    sweep_freq = 420.0 + (900.0 - 420.0) * np.exp(-t / 0.08)
    phase = 2.0 * np.pi * np.cumsum(sweep_freq) / RATE
    x += 0.35 * np.sin(phase) * envelope
    for when in (0.045, 0.105, 0.19):
        tc = time_axis(0.02)
        click = burst(tc, 0.002, rng, high=1500.0) + mode(tc, 1800.0, 0.004, 0.5)
        x += shift(0.25 * click, when, length)
    return normalise(fade_out(x, 0.03), 0.9)


def pocket_bottom(rng: np.random.Generator) -> np.ndarray:
    length = int(0.38 * RATE)
    tk = time_axis(0.2)
    knock = mode(tk, 140.0, 0.040, 1.0) + mode(tk, 260.0, 0.040, 0.5) + 0.4 * burst(tk, 0.004, rng, low=1500.0)
    x = shift(knock, 0.0, length) + shift(0.4 * knock, 0.070, length) + shift(0.2 * knock, 0.150, length)
    return normalise(fade_out(x, 0.03), 0.9)


def cloth_land(rng: np.random.Generator) -> np.ndarray:
    t = time_axis(0.16)
    x = mode(t, 110.0, 0.030, 1.0) + 0.5 * burst(t, 0.015, rng, low=500.0)
    return normalise(fade_out(x, 0.02), 0.5)


def roll_loop(rng: np.random.Generator) -> np.ndarray:
    seconds = 2.0
    n = int(seconds * RATE)
    freqs = np.fft.rfftfreq(n, 1.0 / RATE)
    shape = np.zeros(len(freqs))
    shape[1:] = np.minimum(freqs[1:] / 40.0, 1.0) / np.sqrt(1.0 + (freqs[1:] / 700.0) ** 2) ** 2
    spectrum = shape * np.exp(2j * np.pi * rng.random(len(freqs)))
    noise = np.fft.irfft(spectrum, n)
    noise /= np.max(np.abs(noise))
    t = np.arange(n) / RATE
    wobble = 1.0 + 0.25 * np.sin(2.0 * np.pi * 3.0 * t)  # whole cycles in 2 s: no seam
    x = noise * wobble + 0.08 * np.sin(2.0 * np.pi * 86.0 * t)  # 172 cycles in 2 s
    return normalise(x, 0.7)


SOUNDS = {
    "BallBall": ball_ball,
    "Cushion": cushion,
    "CueStrike": cue_strike,
    "PocketDrop": pocket_drop,
    "PocketBottom": pocket_bottom,
    "ClothLand": cloth_land,
    "RollLoop": roll_loop,
}


def write_wav(path: Path, samples: np.ndarray) -> None:
    data = np.clip(np.round(samples * 32767.0), -32768, 32767).astype("<i2")
    with wave.open(str(path), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(data.tobytes())


def generate(out_dir: Path) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)
    manifest = {}
    for index, (name, make) in enumerate(SOUNDS.items()):
        rng = np.random.default_rng(SEED + index)
        samples = make(rng)
        write_wav(out_dir / f"{name}.wav", samples)
        manifest[name] = {
            "seconds": round(len(samples) / RATE, 4),
            "peak": round(float(np.max(np.abs(samples))), 4),
            "rms": round(float(np.sqrt(np.mean(samples**2))), 4),
        }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=1), encoding="utf-8")
    return manifest


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--out", required=True, type=Path, help="folder for the WAV files")
    args = parser.parse_args()
    for name, info in generate(args.out).items():
        print(f"{name:13s} {info['seconds']:6.3f} s  peak {info['peak']:.3f}  rms {info['rms']:.3f}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
