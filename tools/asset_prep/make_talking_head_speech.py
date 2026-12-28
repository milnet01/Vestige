#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Speak the talking head's lines with a small formant synthesiser (3D_E-1249).

No voice was recorded, sampled or cloned: every sound is a pulse train or
seeded noise shaped by three resonators, so the clip carries no third-party
licence. The phoneme list that makes the sound also gives the mouth cues, so
the two match exactly.

    python3 tools/asset_prep/make_talking_head_speech.py

Writes, the same every run:

  * assets/audio/speech/talking_head.ogg: the voice, mono (needs ffmpeg)
  * assets/audio/speech/talking_head.json: a Rhubarb Lip Sync track for it, plus
    the engine's own "expressionCues"
"""
import json
import pathlib
import subprocess
import tempfile

import numpy as np
from scipy.signal import lfilter

OUT = pathlib.Path(__file__).resolve().parents[2] / "assets/audio/speech"
RATE = 22050
PITCH_HZ = 118.0
PEAK = 0.7

# name: (seconds, F1, F2, F3 in Hz, voice level, noise level, noise centre in Hz,
#        Rhubarb mouth shape). Formants are textbook averages for a male voice.
PHONEMES = {
    "_": (0.10, 500, 1500, 2500, 0.0, 0.0, 0, "X"),
    "AA": (0.15, 730, 1090, 2440, 1.0, 0.0, 0, "D"),
    "AE": (0.14, 660, 1720, 2410, 1.0, 0.0, 0, "C"),
    "AH": (0.09, 640, 1190, 2390, 0.9, 0.0, 0, "C"),
    "EH": (0.12, 530, 1840, 2480, 1.0, 0.0, 0, "C"),
    "ER": (0.13, 490, 1350, 1690, 0.9, 0.0, 0, "E"),
    "IH": (0.09, 390, 1990, 2550, 0.9, 0.0, 0, "B"),
    "IY": (0.14, 270, 2290, 3010, 0.9, 0.0, 0, "B"),
    "OW": (0.17, 480, 900, 2300, 1.0, 0.0, 0, "F"),
    "UW": (0.15, 300, 870, 2240, 0.9, 0.0, 0, "F"),
    "L": (0.08, 360, 1300, 2700, 0.6, 0.0, 0, "H"),
    "M": (0.09, 250, 1000, 2200, 0.45, 0.0, 0, "A"),
    "N": (0.08, 250, 1500, 2500, 0.45, 0.0, 0, "B"),
    "R": (0.08, 330, 1060, 1380, 0.6, 0.0, 0, "E"),
    "V": (0.07, 300, 1200, 2300, 0.4, 0.12, 4000, "G"),
    "W": (0.08, 290, 650, 2150, 0.6, 0.0, 0, "F"),
    "Y": (0.06, 270, 2200, 3000, 0.6, 0.0, 0, "B"),
    "Z": (0.09, 300, 1700, 2600, 0.3, 0.25, 6000, "B"),
    "DH": (0.05, 300, 1400, 2500, 0.4, 0.06, 5000, "B"),
    "JH": (0.09, 300, 1800, 2500, 0.2, 0.35, 3000, "B"),
    "H": (0.07, 500, 1500, 2500, 0.0, 0.18, 1500, "C"),
    "S": (0.11, 300, 1700, 2600, 0.0, 0.35, 6000, "B"),
    "D": (0.05, 300, 1700, 2600, 0.3, 0.15, 3500, "B"),
    "G": (0.05, 300, 1900, 2400, 0.3, 0.12, 2000, "B"),
    "K": (0.07, 400, 1800, 2400, 0.0, 0.25, 2200, "B"),
    "P": (0.07, 400, 1100, 2200, 0.0, 0.12, 900, "A"),
    "T": (0.06, 400, 1800, 2600, 0.0, 0.30, 4500, "B"),
}

# (expression while and after it is said, silence before in seconds, phonemes)
LINES = [
    ("Happy", 0.6, "H EH L OW _ W EH L K AH M"),                    # Hello, welcome.
    ("Surprised", 0.9, "OW _ Y UW _ M UW V D"),                      # Oh! You moved.
    # I am made of simple shapes.
    ("Neutral", 0.9, "AA IY _ AE M _ M EY D _ AH V _ S IH M P L _ SH EY P S"),
    ("Sad", 0.9, "P L IY Z _ D UW _ N AA T _ G OW"),                 # Please do not go.
]
END_SILENCE = 1.6      # so the loop does not run its last line into its first

# Sounds made of two others, or close enough to one.
SPELT_AS = {"EY": ["EH", "IY"], "SH": ["S"]}


def phonemes_of(line):
    for name in line.split():
        yield from SPELT_AS.get(name, [name])


def resonator(signal, freq, bandwidth):
    """One formant: a two-pole filter with unit gain at zero frequency."""
    r = np.exp(-np.pi * bandwidth / RATE)
    a1 = 2.0 * r * np.cos(2.0 * np.pi * freq / RATE)
    a2 = -r * r
    return lfilter([1.0 - a1 - a2], [1.0, -a1, -a2], signal)


def glide(values, lengths, seconds=0.03):
    """Per-sample track that holds each value and slides into the next."""
    track = np.repeat(np.asarray(values, float), lengths)
    width = max(int(seconds * RATE), 1)
    padded = np.pad(track, width, mode="edge")
    smooth = np.convolve(padded, np.ones(width) / width, mode="same")
    return smooth[width:-width]


def filtered(source, tracks, bandwidths, block=64):
    """Runs the source through formants that move every few samples."""
    out = source.copy()
    for track, bandwidth in zip(tracks, bandwidths, strict=True):
        state = np.zeros(2)
        result = np.empty_like(out)
        r = np.exp(-np.pi * bandwidth / RATE)
        for start in range(0, len(out), block):
            freq = track[start]
            a1 = 2.0 * r * np.cos(2.0 * np.pi * freq / RATE)
            a2 = -r * r
            chunk, state = lfilter([1.0 - a1 - a2], [1.0, -a1, -a2],
                                   out[start:start + block], zi=state)
            result[start:start + block] = chunk
        out = result
    return out


def main():
    names, expressions, seconds = [], [], 0.0
    durations = []

    def add(name, length):
        nonlocal seconds
        names.append(name)
        durations.append(length)
        seconds += length

    for expression, pause, line in LINES:
        add("_", pause)
        # The face changes a moment before it speaks, as people's do.
        expressions.append({"start": round(seconds - 0.25, 3), "value": expression})
        for name in phonemes_of(line):
            add(name, PHONEMES[name][0])
    add("_", END_SILENCE)

    lengths = [int(round(d * RATE)) for d in durations]
    total = sum(lengths)
    rows = [PHONEMES[n] for n in names]
    f1, f2, f3 = (glide([row[i] for row in rows], lengths) for i in (1, 2, 3))
    voice = glide([row[4] for row in rows], lengths, 0.02)
    noise_level = glide([row[5] for row in rows], lengths, 0.01)

    # Pitch falls slowly and wavers a little, so the voice is not one flat note.
    t = np.arange(total) / RATE
    pitch = PITCH_HZ * (1.0 + 0.06 * np.sin(2 * np.pi * 0.9 * t) + 0.012 * np.sin(2 * np.pi * 5.1 * t))
    phase = np.cumsum(pitch / RATE)
    pulses = np.diff(np.floor(phase), prepend=0.0)
    glottal = lfilter([1.0], [1.0, -0.96], pulses)          # the voice's falling spectrum
    glottal -= np.mean(glottal)

    rng = np.random.default_rng(1249)
    hiss = rng.standard_normal(total)
    # Breath through the voiced formants keeps vowels from sounding like a buzzer.
    speech = filtered(glottal * voice + 0.01 * hiss * voice, (f1, f2, f3), (80, 100, 140))

    centre = np.repeat([row[6] for row in rows], lengths)
    for freq in sorted({row[6] for row in rows if row[6] > 0}):
        band = resonator(hiss, freq, freq * 0.35)
        band /= np.max(np.abs(band))
        speech += np.where(centre == freq, noise_level, 0.0) * band * np.max(np.abs(speech)) * 0.8

    speech = lfilter([1.0, -0.6], [1.0], speech)            # lips radiate the highs better
    speech *= PEAK / np.max(np.abs(speech))

    cues, start = [], 0
    for row, length in zip(rows, lengths, strict=True):
        end = start + length
        shape = row[7]
        if cues and cues[-1]["value"] == shape:
            cues[-1]["end"] = round(end / RATE, 3)
        else:
            cues.append({"start": round(start / RATE, 3), "end": round(end / RATE, 3), "value": shape})
        start = end

    OUT.mkdir(parents=True, exist_ok=True)
    track = {
        "metadata": {"soundFile": "talking_head.ogg", "duration": round(total / RATE, 3)},
        "mouthCues": cues,
        "expressionCues": expressions,
    }
    (OUT / "talking_head.json").write_text(json.dumps(track, indent=2) + "\n", encoding="utf-8")

    with tempfile.NamedTemporaryFile(suffix=".raw") as raw:
        raw.write((speech * 32767.0).astype("<i2").tobytes())
        raw.flush()
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "s16le", "-ar", str(RATE),
                        "-ac", "1", "-i", raw.name, "-c:a", "libvorbis", "-q:a", "3",
                        "-bitexact", str(OUT / "talking_head.ogg")], check=True)
    print(f"{total / RATE:.2f} s, {len(cues)} mouth cues")


if __name__ == "__main__":
    main()
