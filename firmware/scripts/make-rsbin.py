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
    parser.add_argument('--ric-bin', "-r", type=str, required=False,
      help="RIC binary file to use")
    parser.add_argument('--ric-ver', type=str, required=False,
      help="RIC binary version to include in header")
    parser.add_argument('--barb-bin', "-b", type=str, required=False,
      help="BARB binary file to use")
    parser.add_argument('--barb-ver', type=str, required=False,
      help="BARB binary version to include in header")
    parser.add_argument('--output', "-o", type=str, required=True,
      help="Path to output .rsbin file")
    parser.add_argument('--compat', "-c", type=str, required=True,
      help="Compatibility string to include in header")
    parser.add_argument('--version', "-v", type=str, required=True,
      help="Overall package version string to include in header")

    args = parser.parse_args()

    if not args.ric_bin and not args.barb_bin:
        print("You must specify at least one of --ric-bin or --barb-bin.")
        exit(1)
      
    if args.ric_bin and not os.path.isfile(args.ric_bin):
        print(f"Could not find file {args.ric_bin}")
        exit(1)
    if args.barb_bin and not os.path.isfile(args.barb_bin):
        print(f"Could not find file {args.barb_bin}")
        exit(1)
    if args.barb_bin and not args.barb_ver:
        print(f"BARB binary version is required when using --barb-bin")
        exit(1)
    if args.ric_bin and not args.ric_ver:
        print(f"RIC binary version is required when using --ric-bin")
        exit(1)

    rsBinFilePath = os.path.abspath(args.output)

    header = {
        "compat": args.compat,
        "version": args.version,
        "bins": {}
    }

    offset = 0
    ric_bin_data = None
    barb_bin_data = None

    if args.ric_bin:

      ric_bin_file = open(os.path.abspath(args.ric_bin), 'rb')
      # get the length of the file
      ric_bin_file.seek(0, os.SEEK_END)
      ric_bin_file_size = ric_bin_file.tell()
      ric_bin_file.seek(0)
      ric_bin_data = ric_bin_file.read()
      ric_crc = calc_crc32(ric_bin_data)

      header["bins"]["ric"] = {
          "ver": args.ric_ver,              # Version string of the binary
          "offset": offset,                 # Offset of the binary in the .rsbin file
          "len": ric_bin_file_size,         # Length of the binary in bytes
          "crc": ric_crc,                   # CRC32 of the binary
      }
      offset += ric_bin_file_size
    
    if args.barb_bin:
        
      barb_bin_file = open(os.path.abspath(args.barb_bin), 'rb')
      # get the length of the file
      barb_bin_file.seek(0, os.SEEK_END)
      barb_bin_file_size = barb_bin_file.tell()
      barb_bin_file.seek(0)
      barb_bin_data = barb_bin_file.read()
      barb_crc = calc_crc32(barb_bin_data)

      header["bins"]["barb"] = {
          "ver": args.barb_ver,             # Version string of the binary
          "offset": offset,                # Offset of the binary in the .rsbin file
          "len": barb_bin_file_size,       # Length of the binary in bytes
          "crc": barb_crc,                 # CRC32 of the binary
      }
      offset += barb_bin_file_size

    headerStr = json.dumps(header, separators=(',', ':'))

    rsBinFile = open(rsBinFilePath, "wb")
    rsBinFile.write(bytes(headerStr, 'utf-8'))
    rsBinFile.write(b'\x00')

    if args.ric_bin:
      rsBinFile.write(ric_bin_data)
    if args.barb_bin:
      rsBinFile.write(barb_bin_data)

    rsBinFile.close()

    print(f'Wrote output to {rsBinFilePath}')