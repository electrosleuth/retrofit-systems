#!/usr/bin/env python3

import json
import argparse
import os

# Example: ./scripts/make-rp-only-rsbin.py --input projects/SquidCopro/build/SquidCopro.bin --compat cr-a208 --version 0.0.5 --output projects/SquidCopro/build/SquidCopro.crbin

if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument('--input', "-i", type=str, required=True,
      help="Plain text binary firmware file to use")
    parser.add_argument('--output', "-o", type=str, required=True,
      help="Path to output .crbin file")
    parser.add_argument('--compat', "-c", type=str, required=True,
      help="Compatibility string to include in header")
    parser.add_argument('--version', "-v", type=str, required=True,
      help="Version string to include in header (should match what would be reported by the firmware image)")

    args = parser.parse_args()

    dirName = os.path.dirname(args.input)
    filenameWExt = os.path.basename(args.input)
    filename = os.path.splitext(filenameWExt)[0]
    encryptedBinFilePath = f'{dirName}/{filename}.binenc'
    crBinFilePath = os.path.abspath(args.output)

    binFile = open(args.input, 'rb')

    # get the length of the file
    binFile.seek(0, os.SEEK_END)
    binFileSize = binFile.tell()
    binFile.seek(0)

    # calculate the CRC of the binary according to IEEE802.3 CRC-32 standard
    crc = 0xFFFFFFFF
    for byte in binFile.read():
        crc ^= byte
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0xEDB88320
            else:
                crc >>= 1
    crc = crc ^ 0xFFFFFFFF

    header = {
        "compat": args.compat,
        "version": args.version,
        "bins": {
            "copro": {
                "offset": 0,
                "len": binFileSize,
                "crc": crc,
            },
        }
    }
    headerStr = json.dumps(header, separators=(',', ':'))

    crBinFile = open(crBinFilePath, "wb")
    crBinFile.write(bytes(headerStr, 'utf-8'))
    crBinFile.write(b'\x00')
    binFile.seek(0)
    crBinFile.write(binFile.read())

    crBinFile.close()

    print(f'Wrote output to {crBinFilePath}')