#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

# Takes a text string and generates a mono, 16-bit WAV text-to-speech file at your chosen sample rate
# using Google Text-to-Speech and ffmpeg

from gtts import gTTS
import os
import argparse

def text_to_wav(text, output_file, sample_rate):
    try:
        tts = gTTS(text)
        temp_file = f'gtts_tmp.wav'
        tts.save(temp_file)

        # gtts outputs at 24kHz always. Call ffmpeg at the commmand line to resample to our desired rate
        os.system(f'ffmpeg -i {temp_file} -ar {sample_rate} -ac 1 -sample_fmt s16 {output_file}')

        # Remove the temporary file
        os.remove(temp_file)

    except Exception as e:
        print(f"Error: {e}")

if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument('--text', "-t", type=str, required=True,
      help="Text to convert to speech")
    parser.add_argument('--output', "-o", type=str, required=True,
        help="Output WAV file")
    parser.add_argument('--sample_rate', "-s", type=int, default=22050,
        help="Sample rate for the output WAV file (Defaults to 22.05 kHz)")
    args = parser.parse_args()
    text_to_wav(args.text, args.output, args.sample_rate)
