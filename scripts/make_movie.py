#!/usr/bin/env python3
"""
Encode a sequence of PGM frames (frame_%06d.pgm) into a compact MP4 or GIF movie
suitable for uploading to CEZ / Moodle platforms.
"""

import argparse
import glob
import os
import shutil
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description="Convert PGM frames to MP4 or GIF.")
    parser.add_argument("--input", "-i", required=True, help="Directory containing frame_*.pgm files")
    parser.add_argument("--output", "-o", required=True, help="Output movie path (.mp4 or .gif)")
    parser.add_argument("--fps", type=int, default=20, help="Frames per second (default: 20)")
    parser.add_argument("--scale", type=int, default=3, help="Nearest-neighbor integer upscale factor (default: 3)")
    parser.add_argument("--crf", type=int, default=24, help="H.264 CRF quality for MP4 (higher = smaller file, default: 24)")
    args = parser.parse_args()

    frames = sorted(glob.glob(os.path.join(args.input, "frame_*.pgm")))
    if not frames:
        print(f"Error: no frame_*.pgm files found in {args.input}", file=sys.stderr)
        sys.exit(1)

    os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)

    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        print("Error: ffmpeg not found in PATH. Install ffmpeg to encode MP4/GIF.", file=sys.stderr)
        sys.exit(1)

    # Ensure even width/height for yuv420p H.264 compatibility while preserving crisp pixels
    vf = f"scale=trunc(iw*{args.scale}/2)*2:trunc(ih*{args.scale}/2)*2:flags=neighbor"
    frame_duration = 1.0 / float(args.fps)

    # Use ffmpeg concat demuxer so non-consecutive frame indices (save_every > 1) work on all OSes
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False, encoding="utf-8") as tf:
        concat_path = tf.name
        for frame in frames:
            abs_frame = os.path.abspath(frame).replace("\\", "/").replace("'", "'\\''")
            tf.write(f"file '{abs_frame}'\n")
            tf.write(f"duration {frame_duration:.6f}\n")
        # Repeat last frame per ffmpeg concat demuxer specification
        last_frame = os.path.abspath(frames[-1]).replace("\\", "/").replace("'", "'\\''")
        tf.write(f"file '{last_frame}'\n")

    try:
        if args.output.lower().endswith(".gif"):
            cmd = [
                ffmpeg, "-y",
                "-f", "concat", "-safe", "0", "-i", concat_path,
                "-vf", f"{vf},split[s0][s1];[s0]palettegen=max_colors=4[p];[s1][p]paletteuse",
                args.output,
            ]
        else:
            cmd = [
                ffmpeg, "-y",
                "-f", "concat", "-safe", "0", "-i", concat_path,
                "-vsync", "vfr",
                "-vf", vf,
                "-c:v", "libx264",
                "-pix_fmt", "yuv420p",
                "-crf", str(args.crf),
                "-movflags", "+faststart",
                args.output,
            ]

        print("Running:", " ".join(cmd))
        subprocess.run(cmd, check=True)
    finally:
        if os.path.exists(concat_path):
            os.remove(concat_path)

    size_bytes = os.path.getsize(args.output)
    print(f"Created {args.output} ({len(frames)} frames, {size_bytes / 1024:.1f} KB)")


if __name__ == "__main__":
    main()
