"""Rebuild the short arcade cues with Python 3. No build-time dependencies."""

from math import exp, sin, tau
from pathlib import Path
from struct import pack
import wave

RATE = 44100
OUTPUT = Path(__file__).resolve().parents[1] / "data/Audios/SFX/chimes"


def render(name, notes, spacing, decay):
    """Pluck a sequence of MIDI notes with a soft attack and a bright transient."""
    length = round(RATE * decay)
    samples = [0.0] * (round((len(notes) - 1) * spacing * RATE) + length)
    for i, note in enumerate(notes):
        start = round(i * spacing * RATE)
        frequency = 440 * 2 ** ((note - 69) / 12)
        for j in range(length):
            t = j / RATE
            phase = tau * frequency * t + 0.4 * (1 - exp(-300 * t))
            envelope = min(1, t / 0.002, (length - j) / (0.008 * RATE))
            body = sin(phase) + 0.13 * sin(3 * phase)
            bell = 0.38 * sin(2 * phase) + 0.12 * sin(4.02 * phase)
            samples[start + j] += envelope * exp(-4 * t / decay) * (
                body + bell * exp(-36 * t)
            )

    save(name, samples)


def impact(name, frequency, decay):
    """Combine a descending low strike and a short, higher wooden click."""
    samples = []
    for j in range(round(RATE * decay)):
        t = j / RATE
        phase = tau * (frequency * t + 1.7 * (1 - exp(-215 * t)))
        body = sin(phase) + 0.44 * sin(2 * phase)
        click = sin(tau * 1210 * t) + 0.5 * sin(tau * 2680 * t)
        strike = body * exp(-6 * t / decay) + 0.58 * click * exp(-340 * t)
        samples.append(min(1, t / 0.0005) * strike)
    save(name, samples)


def save(name, samples):
    gain = 16384 / max(map(abs, samples))
    with wave.open(str(OUTPUT / (name + ".wav")), "wb") as wav:
        wav.setparams((1, 2, RATE, len(samples), "NONE", ""))
        wav.writeframes(b"".join(pack("<h", round(s * gain)) for s in samples))


if __name__ == "__main__":
    OUTPUT.mkdir(parents=True, exist_ok=True)
    impact("step", 260, 0.05)
    render("focus", [76], 0, 0.074)
    render("back", [76, 69], 0.055, 0.136)
    render("denied", [52, 49], 0.068, 0.106)
    for rows in range(1, 5):
        render(f"clear{rows}", [72, 76, 79, 84, 88][: rows + 1], 0.047, 0.21)
    render("spin", [81, 76, 72, 84], 0.045, 0.21)
    render("perfect", [72, 76, 79, 83, 84, 88, 91, 96], 0.058, 0.39)
    render("finish", [67, 72, 76, 79, 76, 84], 0.087, 0.45)
    render("draw", [72, 67, 72], 0.12, 0.38)
