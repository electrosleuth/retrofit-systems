#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import sys
import numpy as np
from scipy.io.wavfile import read
import argparse

def wav_to_c_arrays(folder, output_header, values_per_line=32, value_width=6):
    """
    Converts WAV files in a folder to a C header file with aligned audio data arrays.
    Trims silence (zero samples) from the beginning and end of each WAV file.
    
    Args:
        folder (str): Path to the folder containing WAV files.
        output_header (str): Path to the output header file.
        values_per_line (int): Number of values per line in the C array.
        value_width (int): Width of each value in characters (for alignment).
    """
    try:
        # Check if the folder exists
        if not os.path.isdir(folder):
            raise FileNotFoundError(f"The folder '{folder}' does not exist.")
        
        header_content = (
            "// SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>\n"
            "// SPDX-License-Identifier: GPL-3.0-or-later\n\n"
            "#pragma once\n\n"
            "#include <stdint.h>\n"
        )
        file_count = 0

        # Iterate over WAV files in the folder
        for filename in os.listdir(folder):
            if filename.endswith(".wav"):
                wav_path = os.path.join(folder, filename)

                # Read the WAV file
                sample_rate, data = read(wav_path)

                # Validate format
                if sample_rate != 22050:
                    raise ValueError(f"{filename} does not have a sample rate of 22.05 kHz.")
                if data.dtype != np.int16:
                    raise ValueError(f"{filename} is not in 16-bit format.")
                if len(data.shape) > 1:
                    raise ValueError(f"{filename} is not mono (single channel).")

                # Trim silence (zero samples) from the beginning and end
                non_zero_indices = np.nonzero(data)[0]
                if len(non_zero_indices) == 0:
                    raise ValueError(f"{filename} contains only silence.")
                start_index = non_zero_indices[0]
                end_index = non_zero_indices[-1] + 1
                trimmed_data = data[start_index:end_index]

                # Prepare C array
                base_name = os.path.splitext(filename)[0].upper()
                c_array_name = f"UISND_DATA_{base_name}"

                # Format the data with constant-width values and line breaks
                formatted_data = [
                    f"{value:{value_width}}" for value in trimmed_data
                ]
                c_array_lines = [
                    ', '.join(formatted_data[i:i+values_per_line])
                    for i in range(0, len(formatted_data), values_per_line)
                ]
                c_array = ',\n    '.join(c_array_lines)

                # Add to header content
                header_content += f"""
// Audio data for {filename}
#define {c_array_name}_SAMPLE_RATE {sample_rate}

static const int16_t {c_array_name}[] = {{
    {c_array}
}};
"""
                file_count += 1

        if file_count == 0:
            raise ValueError("No valid WAV files found in the folder.")

        # Write to the output header file
        with open(output_header, "w") as header_file:
            header_file.write(header_content)

        print(f"Header file '{output_header}' created with {file_count} audio arrays.")

    except Exception as e:
        print(f"Error: {e}")
        sys.exit(1)

if __name__ == "__main__":
    # Argument parser
    parser = argparse.ArgumentParser(description="Convert 16-bit mono 22.05kHz WAV files in a folder to a single C header file.")
    parser.add_argument('--values-per-line', "-v", type=int, default=32,
      help="Number of values per line in the generated C array. Default is 32.")
    parser.add_argument("input_folder", help="Path to the folder containing WAV files.")
    parser.add_argument("output_header", help="Path to the output C header file.")

    args = parser.parse_args()

    # Run the conversion
    wav_to_c_arrays(args.input_folder, args.output_header, args.values_per_line)
