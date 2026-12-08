
# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

import json
import argparse
import os

if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument('--serial', "-s", type=str, required=True,
      help="Display representation of serial number")
    parser.add_argument('--productId', "-i", type=int, required=True,
      help="uint32 product identifier code")
    parser.add_argument('--port', "-p", type=str, required=True,
      help="UART port where the DUT is connected")
    # parser.add_argument('--key', "-k", type=str, required=True,
    #   help="Path to AES128 flash encryption key binary file")
    parser.add_argument("--no-confirm", action="store_true",
      help="Don't ask for confirmation when burning fuses - BE CAREFUL!")

    args = parser.parse_args()

    dispSN = args.serial

    prodClass = ord(dispSN[0:1])
    prodNum = int(dispSN[1:4])
    hwVariant = ord(dispSN[4:5])
    hwRev = ord(dispSN[5:6])
    cmCode = ord(dispSN[6:7])
    buildWeek = int(dispSN[7:9])
    buildYear = int(dispSN[9:11])
    sequenceNum = int(dispSN[11:15])

    print(f'''
  \tProdClass   = {chr(prodClass)}
  \tProdNum     = {prodNum}
  \tHWVariant   = {chr(hwVariant)}
  \tHWRev       = {chr(hwRev)}
  \tCM code     = {chr(cmCode)}
  \tBuild Week  = {buildWeek}
  \tBuild Year  = {buildYear}
  \tSequence    = {sequenceNum}
  \tProduct Id  = {args.productId}
''')

    block3Array = [0] * 32

    # fill out serial number
    block3Array[0] = prodClass
    block3Array[1] = (prodNum >> 8)
    block3Array[2] = (prodNum & 0xFF)
    block3Array[4] = hwVariant
    block3Array[3] = hwRev
    block3Array[5] = cmCode
    block3Array[6] = buildWeek
    block3Array[7] = buildYear
    block3Array[8] = (sequenceNum >> 8)
    block3Array[9] = (sequenceNum & 0xFF)

    # fill out product Id, little endian
    block3Array[10] = args.productId & 0xFF
    block3Array[11] = (args.productId >> 8) & 0xFF
    block3Array[12] = (args.productId >> 16) & 0xFF
    block3Array[13] = (args.productId >> 24) & 0xFF

    block3Bytes = bytearray(block3Array)

    block3FilePath = '/tmp/esp_sn.bin'
    with open(block3FilePath, "wb") as b3File:
        b3File.write(block3Bytes)

    # # burn the AES flash encryption key to block 1
    # aesKeyCmd = f'''espefuse.py -c esp32 --port {args.port} {"--do-not-confirm" if args.no_confirm else ""} \
    #   burn_key flash_encryption {args.key}'''
    # return_code = os.system(aesKeyCmd)
    # if return_code != 0:
    #     print("Flash encryption key fuse burning failed!")
    #     exit(1)

    # TODO not enabling all the flash encryption protection stuff

    # # enable flash encryption, configured for pre-encrypted binaries
    # flashEncCmd = f'''espefuse.py -c esp32 --port {args.port} {"--do-not-confirm" if args.no_confirm else ""} \
    #   burn_efuse FLASH_CRYPT_CNT 1 \
    #   FLASH_CRYPT_CONFIG 0xF \
    #   JTAG_DISABLE 1 \
    #   DISABLE_DL_DECRYPT 1 \
    #   DISABLE_DL_CACHE 1'''
    # return_code = os.system(flashEncCmd)
    # if return_code != 0:
    #     print("Flash encryption enable burning failed!")
    #     exit(1)

    # burn the product id + serial number to block 3
    crDataCmd = f'''espefuse.py -c esp32 --port {args.port} {"--do-not-confirm" if args.no_confirm else ""} \
      burn_block_data --offset 0 BLOCK3 {block3FilePath}'''
    return_code = os.system(crDataCmd)
    if return_code != 0:
        print("CR data fuse burning failed!")
        exit(1)

    # # disable further writes to BLOCK3 by setting WR_DIS.BLOCK3 (bit 9)
    # crDataLockCmd = f'''espefuse.py -c esp32 --port {args.port} {"--do-not-confirm" if args.no_confirm else ""} \
    #   burn_bit BLOCK0 9'''
    # return_code = os.system(crDataLockCmd)
    # if return_code != 0:
    #     print("CR datafuse locking failed!")
    #     exit(1)
