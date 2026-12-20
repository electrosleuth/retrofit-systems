#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import argparse
from subprocess import run, CalledProcessError
import sys

# Eg: ./scripts/make-ui-sound-header.py --source-folder ./sounds/source --temp-wav-folder /tmp --output-header ./main/UISounds.h --values-per-line 16

def convert_source_to_wavs(input_folder, output_folder):
    """
    Converts source audio files to mono, 16-bit, 22.05 kHz WAV format using FFmpeg.
    """
    try:
        script = "scripts/source_to_wavfolder.py"
        run(["python3", script, input_folder, output_folder], check=True)
    except CalledProcessError as e:
        print(f"Error during source-to-WAV conversion: {e}")
        sys.exit(1)

def generate_header_from_wavs(input_folder, output_header, values_per_line=32):
    """
    Converts WAV files to a C header file with audio data arrays.
    """
    try:
        script = "scripts/wavfolder_to_header.py"
        run([
            "python3", script,
            "--values-per-line", str(values_per_line),
            input_folder,
            output_header,
        ], check=True)
    except CalledProcessError as e:
        print(f"Error during WAV-to-header conversion: {e}")
        sys.exit(1)

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Process sound files into a C header file.")
    parser.add_argument(
        "--source-folder",
        default="sounds/source",
        help="Path to the folder containing source sound files. Default is 'sounds/source'."
    )
    parser.add_argument(
        "--temp-wav-folder",
        default="sounds/processed_wavs",
        help="Path to the temporary folder to store processed WAV files. Default is 'sounds/processed_wavs'."
    )
    parser.add_argument(
        "--output-header",
        default="main/UISounds.h",
        help="Path to the output C header file. Default is 'main/UISounds.h'."
    )
    parser.add_argument(
        "--values-per-line",
        type=int,
        default=32,
        help="Number of values per line in the generated C array. Default is 32."
    )

    args = parser.parse_args()

    # Step 1: Convert source audio files to mono 16-bit 22.05 kHz WAVs
    print(f"Converting source audio files from '{args.source_folder}' to WAVs in '{args.temp_wav_folder}'...")
    convert_source_to_wavs(args.source_folder, args.temp_wav_folder)

    # Step 2: Generate a C header from the processed WAVs
    print(f"Generating C header file '{args.output_header}' from WAVs in '{args.temp_wav_folder}'...")
    generate_header_from_wavs(args.temp_wav_folder, args.output_header, args.values_per_line)

    print("Processing complete.")
