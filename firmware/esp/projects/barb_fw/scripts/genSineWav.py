# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

import numpy as np
from scipy.io.wavfile import write

# Parameters
sample_rate = 16000  # 16 kHz
duration = 0.5       # 0.5 seconds
frequency = 440.0    # 440 Hz (A4)

# Generate the sine wave
t = np.linspace(0, duration, int(sample_rate * duration), endpoint=False)
sine_wave = 0.5 * np.sin(2 * np.pi * frequency * t)  # 0.5 to adjust amplitude

# Scale to 16-bit integer
sine_wave_int16 = np.int16(sine_wave * 32767)

# Save as WAV file
write("sine_440Hz_16kHz.wav", sample_rate, sine_wave_int16)
print("WAV file created successfully.")
