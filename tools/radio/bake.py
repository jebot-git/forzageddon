#!/usr/bin/env python3
"""Bake the full regional radio recordings with XR64's MOP1 encoder."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile


TOOLS = Path(__file__).resolve().parent
PROJECT = TOOLS.parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sources", type=Path, help="directory of <slug>.source.mp3 artist downloads")
    parser.add_argument("tracks", nargs="*", help="track slugs (default: all)")
    args = parser.parse_args()
    catalog = json.loads((TOOLS / "sources.json").read_text())
    for slug in args.tracks:
        if slug not in catalog:
            parser.error(f"unknown recording: {slug}")

    asset_dir = PROJECT / "assets" / "radio"
    asset_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=PROJECT) as work:
        work = Path(work)
        encoder = work / "encode"
        engine = PROJECT / "engine"
        opus = subprocess.check_output(["pkg-config", "--cflags", "--libs", "opus"], text=True)
        subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++20", "-O2",
                        "-I", str(engine / "include"), str(TOOLS / "encode.cpp"),
                        str(engine / "src/mop.cpp"), *shlex.split(opus), "-o", str(encoder)],
                       check=True)
        pcm = work / "stereo.f32"
        fmt = "f32le" if sys.byteorder == "little" else "f32be"
        for slug in args.tracks or catalog:
            source = args.sources / f"{slug}.source.mp3"
            track = catalog[slug]
            with source.open("rb") as stream:
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
            if digest != track["sha256"]:
                raise ValueError(f"{source} differs from the credited source recording")
            subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-y", "-i", str(source),
                            "-map", "0:a:0", "-af", f"volume={track['gain_db']}dB",
                            "-ar", "48000", "-ac", "2", "-f", fmt, str(pcm)], check=True)
            destination = asset_dir / f"{slug}.mop"
            pending = work / "track.mop"
            subprocess.run([str(encoder), str(pcm), str(pending)], check=True)
            pending.chmod(0o644)
            pending.replace(destination)
            print(f"{slug}  {pcm.stat().st_size // 8} frames  {destination.stat().st_size} bytes", flush=True)


if __name__ == "__main__":
    main()
