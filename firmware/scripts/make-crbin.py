#!/usr/bin/env python3

import json
import argparse
import os

def calc_crc32(data):
    """
    Calculate the CRC32 of the given data according to IEEE802.3 CRC-32 standard.
    """
    crc = 0xFFFFFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0xEDB88320
            else:
                crc >>= 1
    return crc ^ 0xFFFFFFFF

if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument('--pico-bin', "-r", type=str, required=False,
      help="RP2040 binary file to use")
    parser.add_argument('--pico-ver', type=str, required=False,
      help="RP2040 binary version to include in header")
    parser.add_argument('--esp-bin', "-e", type=str, required=False,
      help="ESP32 binary file to use")
    parser.add_argument('--esp-ver', type=str, required=False,
      help="ESP32 binary version to include in header")
    parser.add_argument('--output', "-o", type=str, required=True,
      help="Path to output .crbin file")
    parser.add_argument('--compat', "-c", type=str, required=True,
      help="Compatibility string to include in header")
    parser.add_argument('--version', "-v", type=str, required=True,
      help="Overall package version string to include in header")

    args = parser.parse_args()

    if not args.pico_bin and not args.esp_bin:
        print("You must specify at least one of --pico-bin or --esp-bin.")
        exit(1)
      
    if args.pico_bin and not os.path.isfile(args.pico_bin):
        print(f"Could not find file {args.pico_bin}")
        exit(1)
    if args.esp_bin and not os.path.isfile(args.esp_bin):
        print(f"Could not find file {args.esp_bin}")
        exit(1)
    if args.esp_bin and not args.esp_ver:
        print(f"ESP32 binary version is required when using --esp-bin")
        exit(1)
    if args.pico_bin and not args.pico_ver:
        print(f"RP2040 binary version is required when using --pico-bin")
        exit(1)

    dirName = os.path.dirname(args.pico_bin)
    filenameWExt = os.path.basename(args.pico_bin)
    filename = os.path.splitext(filenameWExt)[0]
    crBinFilePath = os.path.abspath(args.output)

    header = {
        "compat": args.compat,
        "version": args.version,
        "bins": {}
    }

    offset = 0
    pico_bin_data = None
    esp_bin_data = None

    if args.pico_bin:

      pico_bin_file = open(os.path.abspath(args.pico_bin), 'rb')
      # get the length of the file
      pico_bin_file.seek(0, os.SEEK_END)
      pico_bin_file_size = pico_bin_file.tell()
      pico_bin_file.seek(0)
      pico_bin_data = pico_bin_file.read()
      pico_crc = calc_crc32(pico_bin_data)

      header["bins"]["copro"] = {
          "ver": args.pico_ver,             # Version string of the binary
          "offset": offset,                 # Offset of the binary in the .crbin file
          "len": pico_bin_file_size,        # Length of the binary in bytes
          "crc": pico_crc,                  # CRC32 of the binary
      }
      offset += pico_bin_file_size
    
    if args.esp_bin:
        
      esp_bin_file = open(os.path.abspath(args.esp_bin), 'rb')
      # get the length of the file
      esp_bin_file.seek(0, os.SEEK_END)
      esp_bin_file_size = esp_bin_file.tell()
      esp_bin_file.seek(0)
      esp_bin_data = esp_bin_file.read()
      esp_crc = calc_crc32(esp_bin_data)

      header["bins"]["esp"] = {
          "ver": args.esp_ver,             # Version string of the binary
          "offset": offset,                # Offset of the binary in the .crbin file
          "len": esp_bin_file_size,        # Length of the binary in bytes
          "crc": esp_crc,                  # CRC32 of the binary
      }
      offset += esp_bin_file_size

    headerStr = json.dumps(header, separators=(',', ':'))

    crBinFile = open(crBinFilePath, "wb")
    crBinFile.write(bytes(headerStr, 'utf-8'))
    crBinFile.write(b'\x00')

    if args.pico_bin:
      crBinFile.write(pico_bin_data)
    if args.esp_bin:
      crBinFile.write(esp_bin_data)

    crBinFile.close()

    print(f'Wrote output to {crBinFilePath}')