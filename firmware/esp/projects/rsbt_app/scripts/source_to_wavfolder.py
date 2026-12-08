#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import subprocess
import argparse

def convert_audio_files(input_folder, output_folder):
    try:
        # Check if input folder exists
        if not os.path.isdir(input_folder):
            raise FileNotFoundError(f"The input folder '{input_folder}' does not exist.")

        # Create output folder if it doesn't exist
        os.makedirs(output_folder, exist_ok=True)

        # Iterate over files in the input folder
        for filename in os.listdir(input_folder):
            input_path = os.path.join(input_folder, filename)
            base_name, ext = os.path.splitext(filename)
            ext = ext.lower()

            # Skip non-audio files
            if ext not in ['.wav', '.mp3', '.aac', '.flac', '.ogg']:
                print(f"Skipping non-audio file: {filename}")
                continue

            # Prepare output file path
            output_path = os.path.join(output_folder, f"{base_name}.wav")

            # Use ffmpeg to convert the file
            ffmpeg_command = [
                "ffmpeg", "-y",  # Overwrite output files if they exist
                "-i", input_path,       # Input file
                "-ac", "1",             # Mono audio
                "-ar", "22050",         # Sample rate 22.05 kHz
                "-sample_fmt", "s16",   # 16-bit audio
                output_path             # Output file
            ]

            try:
                subprocess.run(ffmpeg_command, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                print(f"Converted {filename} to {output_path}")
            except subprocess.CalledProcessError as e:
                print(f"Error converting {filename}: {e.stderr.decode('utf-8')}")

        print("Audio conversion complete.")
    except Exception as e:
        print(f"Error: {e}")
        sys.exit(1)

if __name__ == "__main__":
    # Argument parser
    parser = argparse.ArgumentParser(description="Convert audio files in a folder to mono, 16-bit, 22.05 kHz WAV format.")
    parser.add_argument("input_folder", help="Path to the folder containing input audio files.")
    parser.add_argument("output_folder", help="Path to the folder to save converted WAV files.")

    args = parser.parse_args()

    # Run the conversion
    convert_audio_files(args.input_folder, args.output_folder)
