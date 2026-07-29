#!/usr/bin/env python3
"""Prepare emote GIF assets for WT32-SC01 SPIFFS.

Downloads the ESP Emote Pack from Espressif, resizes GIFs to 120x120,
splits intro+loop GIFs into separate files, and outputs to data/emotes/.
"""

import os
import sys
import io
import glob
import shutil
import urllib.request
import tempfile
import zipfile
from PIL import Image

EMOTE_PACK_URL = "https://dl.espressif.com/AE/Emote%20Pack.zip"
TARGET_SIZE = (120, 120)
OUTPUT_DIR = os.path.join(os.path.dirname(__file__), "..", "data", "emotes")

# Mapping: AiEmotion enum value -> (source GIF filename, segment plan)
# Filenames with [Xs, Ys] have intro+loop segments
EMOTE_MAP = {
    "normal":    ("smile_[0.5s].gif",            "loop"),
    "happy":     ("laugh_[0.5s, 1.0s].gif",      "intro_loop"),
    "sad":       ("sad_[0.5s,1.5s].gif",          "intro_loop"),
    "angry":     ("angry_[2.0s].gif",             "loop"),
    "cool":      ("confident_[0.8s].gif",         "loop"),
    "surprised": ("shocked_[0.5s, 1.0s].gif",    "intro_loop"),
    "playful":   ("snigger_[1.0s].gif",           "loop"),
    "loving":    ("shy_[2.0s, 4.0s].gif",         "intro_loop"),
    "music":     ("music_[2.5s].gif",             "loop"),
    "sleepy":    ("yawn_[2.0s].gif",              "loop"),
}


def resize_gif(input_path, output_path, size=TARGET_SIZE, loop_count=0):
    """Resize a GIF to the given size, preserving frame timing."""
    im = Image.open(input_path)
    nframes = getattr(im, 'n_frames', 1)

    frames = []
    durations = []
    for i in range(nframes):
        im.seek(i)
        frame = im.convert('RGBA').resize(size, Image.LANCZOS)
        frames.append(frame)
        durations.append(im.info.get('duration', 50))

    frames[0].save(
        output_path, format='GIF', save_all=True,
        append_images=frames[1:], duration=durations,
        loop=loop_count, disposal=2, optimize=True
    )
    return os.path.getsize(output_path)


def split_intro_loop_gif(input_path, intro_path, loop_path, size=TARGET_SIZE):
    """Split a GIF with intro+loop segments into two separate GIFs.

    The ESP Emote Pack GIFs with [Xs, Ys] naming have:
    - First X seconds = intro (play once)
    - Remaining = loop (play forever)

    We detect the split point from the filename timing info.
    """
    # Parse intro duration from filename like "laugh_[0.5s, 1.0s].gif"
    basename = os.path.basename(input_path)
    # Extract timing: find the bracket content
    start = basename.find('[')
    end = basename.find(']')
    if start < 0 or end < 0:
        # No timing info, treat as simple loop
        resize_gif(input_path, loop_path, size, loop_count=0)
        return None, os.path.getsize(loop_path)

    timing_str = basename[start+1:end]
    parts = [p.strip().rstrip('s') for p in timing_str.split(',')]
    intro_sec = float(parts[0])

    im = Image.open(input_path)
    nframes = getattr(im, 'n_frames', 1)

    # Calculate intro frame count from duration
    total_duration_ms = 0
    frame_durations = []
    for i in range(nframes):
        im.seek(i)
        d = im.info.get('duration', 50)
        frame_durations.append(d)
        total_duration_ms += d

    intro_ms = intro_sec * 1000
    intro_frame_count = 0
    accum = 0
    for i, d in enumerate(frame_durations):
        accum += d
        if accum >= intro_ms:
            intro_frame_count = i + 1
            break

    if intro_frame_count == 0 or intro_frame_count >= nframes:
        # Can't split, treat as simple loop
        resize_gif(input_path, loop_path, size, loop_count=0)
        return None, os.path.getsize(loop_path)

    # Extract intro frames
    intro_frames = []
    intro_durations = []
    for i in range(intro_frame_count):
        im.seek(i)
        frame = im.convert('RGBA').resize(size, Image.LANCZOS)
        intro_frames.append(frame)
        intro_durations.append(frame_durations[i])

    intro_frames[0].save(
        intro_path, format='GIF', save_all=True,
        append_images=intro_frames[1:], duration=intro_durations,
        loop=1, disposal=2, optimize=True
    )

    # Extract loop frames
    loop_frames = []
    loop_durations = []
    for i in range(intro_frame_count, nframes):
        im.seek(i)
        frame = im.convert('RGBA').resize(size, Image.LANCZOS)
        loop_frames.append(frame)
        loop_durations.append(frame_durations[i])

    loop_frames[0].save(
        loop_path, format='GIF', save_all=True,
        append_images=loop_frames[1:], duration=loop_durations,
        loop=0, disposal=2, optimize=True
    )

    intro_sz = os.path.getsize(intro_path)
    loop_sz = os.path.getsize(loop_path)
    return intro_sz, loop_sz


def main():
    os.makedirs(OUTPUT_DIR, exist_ok=True)

    # Download and extract
    print("Downloading ESP Emote Pack...")
    zip_path = os.path.join(tempfile.gettempdir(), "emote_pack.zip")
    if not os.path.exists(zip_path):
        urllib.request.urlretrieve(EMOTE_PACK_URL, zip_path)
    print(f"  Saved to {zip_path}")

    extract_dir = os.path.join(tempfile.gettempdir(), "emote_pack_extracted")
    gif_dir = os.path.join(extract_dir, "gif")
    if not os.path.exists(gif_dir):
        with zipfile.ZipFile(zip_path, 'r') as z:
            for member in z.namelist():
                if member.startswith("gif/"):
                    z.extract(member, extract_dir)
    print(f"  Extracted to {gif_dir}")

    total_size = 0
    for name, (src_file, plan) in EMOTE_MAP.items():
        src_path = os.path.join(gif_dir, src_file)
        if not os.path.exists(src_path):
            print(f"  WARNING: {src_file} not found, skipping {name}")
            continue

        if plan == "intro_loop":
            intro_path = os.path.join(OUTPUT_DIR, f"{name}_intro.gif")
            loop_path = os.path.join(OUTPUT_DIR, f"{name}_loop.gif")
            intro_sz, loop_sz = split_intro_loop_gif(src_path, intro_path, loop_path)
            if intro_sz is not None:
                print(f"  {name}: intro={intro_sz/1024:.0f}KB, loop={loop_sz/1024:.0f}KB")
                total_size += intro_sz + loop_sz
            else:
                print(f"  {name}: loop only={loop_sz/1024:.0f}KB")
                total_size += loop_sz
        else:
            out_path = os.path.join(OUTPUT_DIR, f"{name}_loop.gif")
            sz = resize_gif(src_path, out_path, loop_count=0)
            print(f"  {name}: {sz/1024:.0f}KB")
            total_size += sz

    print(f"\nTotal: {total_size/1024:.0f}KB in {OUTPUT_DIR}")
    print(f"SPIFFS capacity: 896KB -- {'OK' if total_size < 896*1024 else 'TOO LARGE'}")


if __name__ == "__main__":
    main()
