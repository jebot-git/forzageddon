#!/usr/bin/env python3
"""Bake British-English co-driver cues as 24 kHz mono signed PCM."""
import argparse
from array import array
import math
import sys
import pathlib
import subprocess
import tempfile
import wave

from piper_tts import PiperVoice, SynthesisConfig

CALLS = {
    "ready": "Ready, here we go.",
    "left_5": "Left five.",
    "left_3": "Left three.",
    "left_1": "Left one.",
    "hairpin_left": "Hairpin left.",
    "right_5": "Right five.",
    "right_3": "Right three.",
    "right_1": "Right one.",
    "hairpin_right": "Hairpin right.",
    "finish": "To the finish.",
    "twenty": "Twenty,",
    "fifty": "Fifty,",
    "hundred": "One hundred,",
    "junction_left": "Left at the junction.",
    "junction_right": "Right at the junction.",
    "hairpin_junction_left": "Hairpin left at the junction.",
    "keep_left": "Keep left at the fork.",
    "keep_right": "Keep right at the fork.",
    "junction_straight": "Straight through the junction.",
    "onto_dam": "Onto the dam.",
    "bridge": "Over bridge.",
    "hairpin_right_drop": "Hairpin right. Caution, drop outside.",
    "drop_left": "Caution, steep drop on the left.",
}


def match_level(samples):
    rms = math.sqrt(sum(x * x for x in samples) / len(samples))
    gain = .12 * 32767 / rms
    knee, span = .62 * 32767, .20 * 32767
    for sample in samples:
        scaled = sample * gain
        if abs(scaled) > knee:
            scaled = math.copysign(knee + span * math.tanh((abs(scaled) - knee) / span), scaled)
        yield round(scaled)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("model", type=pathlib.Path, help="Piper ONNX file with its adjacent .onnx.json")
    args = parser.parse_args()
    voice = PiperVoice.load(args.model)
    config = SynthesisConfig(length_scale=1.0, noise_scale=.35, noise_w_scale=.40)
    directory = pathlib.Path(__file__).resolve().parents[1] / "assets" / "audio"
    with tempfile.TemporaryDirectory() as work:
        wav = pathlib.Path(work) / "call.wav"
        for name, words in CALLS.items():
            with wave.open(str(wav), "wb") as target:
                voice.synthesize_wav(words, target, syn_config=config)
            pause = 0.14 if name in {"twenty", "fifty", "hundred"} else 0.06
            raw = subprocess.check_output([
                "ffmpeg", "-nostdin", "-loglevel", "error", "-y", "-i", str(wav),
                "-af", "silenceremove=start_periods=1:start_threshold=-52dB:start_silence=0.015,"
                       "areverse,silenceremove=start_periods=1:start_threshold=-52dB:start_silence=0.025,"
                       f"areverse,apad=pad_dur={pause}",
                "-ar", "24000", "-ac", "1", "-f", "s16le", "-",
            ])
            samples = array("h", raw)
            if sys.byteorder != "little":
                samples.byteswap()
            normalized = array("h", match_level(samples))
            if sys.byteorder != "little":
                normalized.byteswap()
            (directory / f"pace_{name}.pcm").write_bytes(normalized.tobytes())


if __name__ == "__main__":
    main()
