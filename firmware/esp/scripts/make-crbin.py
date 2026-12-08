
import json
import argparse
import os

# Example: python scripts/make-crbin.py --input build/BA30.bin --compat cr-ba30 --version 2.0.2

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

    aesCmd = f'openssl enc -aes-128-cbc -K 64af72cc02be35c854e4649c3305f340 -iv 0 -in {args.input} -out {encryptedBinFilePath}'
    os.system(aesCmd)

    header = {
        "compat": args.compat,
        "version": args.version
    }
    headerStr = json.dumps(header, separators=(',', ':'))

    encBinFile = open(encryptedBinFilePath, 'rb')
    crBinFile = open(crBinFilePath, "wb")
    crBinFile.write(bytes(headerStr, 'utf-8'))
    crBinFile.write(b'\x00')
    crBinFile.write(encBinFile.read())

    crBinFile.close()

    print(f'Wrote output to {crBinFilePath}')