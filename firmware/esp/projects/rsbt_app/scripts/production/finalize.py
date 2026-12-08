#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

import json
import argparse
import os
import subprocess
import re
import datetime

# ==================== HELPERS

# Example: ./finalize.py --session session.json --database serial_database.json

def has_duplicate_serial(json_list, target_serial):
    for item in json_list:
        # Assuming each item is a dictionary-like object with a "mac_address" field
        if "serial" in item and item["serial"] == target_serial:
            return True
    return False

def get_model_string_from_product_id(prod_id):

    # add additional mappings from prod_id -> model name for future products
    switch_dict = {
          208: 'A208'
          }
    result = switch_dict.get(prod_id, 'UNKNOWN')
    return result

def validate_input(input_str, pattern):
    return re.match(pattern, input_str)

def format_serial_number(model, hw_variant, hw_revision, cm_identifier, production_week, production_year, sequence):
    model_pattern = r'^[A-Z]\d{3}$'
    hw_variant_pattern = r'^[A-Z]$'
    hw_revision_pattern = r'^[A-Z]$'
    cm_identifier_pattern = r'^[A-Z]$'
    week_year_pattern = r'^\d{2}$'
    sequence_pattern = r'^\d{4}$'
    
    if not validate_input(model, model_pattern):
        raise ValueError("Invalid model name format")
    if not validate_input(hw_variant, hw_variant_pattern):
        raise ValueError("Invalid HW variant format")
    if not validate_input(hw_revision, hw_revision_pattern):
        raise ValueError("Invalid HW revision format")
    if not validate_input(cm_identifier, cm_identifier_pattern):
        raise ValueError("Invalid CM identifier format")
    if not validate_input(str(production_week).zfill(2), week_year_pattern):
        raise ValueError("Invalid production week format")
    if not validate_input(str(production_year).zfill(2), week_year_pattern):
        raise ValueError("Invalid production year format")
    if not validate_input(str(sequence).zfill(4), sequence_pattern):
        raise ValueError("Invalid sequence format")
    
    formatted_serial = f"{model}{hw_variant}{hw_revision}{cm_identifier}{production_week:02d}{production_year:02d}{sequence:04d}"
    return formatted_serial

def validate_directory_path(path):
    # Expand any user-tilde shortcuts
    expanded_path = os.path.expanduser(path)
    
    # Check if the path exists and is a directory
    if os.path.exists(expanded_path) and os.path.isdir(expanded_path):
        return expanded_path
    else:
        return None

# ======================== MAIN

if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument('-s', '--session', type=str, default="session.json",
        help="Path to session JSON file")
    parser.add_argument('-d', '--database', type=str, default="serial_database.json",
        help="Path to database JSON file")
    parser.add_argument("--skip-fuses", action="store_true",
      help="Don't write any fuses, increment session values, or add anything to the database")
    parser.add_argument("--no-confirm", action="store_true",
      help="Don't require confirmation of fuse-burning commands. Use with caution.")
    args = parser.parse_args()

    script_dir = os.path.dirname(os.path.realpath(__file__))

    # Read the session file
    with open(args.session, "r") as session_file:
        session = json.load(session_file)

    # Read the database file
    with open(args.database, "r") as database_file:
        database = json.load(database_file)

    units_list = database["units"]

    serial = format_serial_number(get_model_string_from_product_id(session["product_id"]),
                                    session["hw_variant"],
                                    session["hw_revision"],
                                    session["cm_id"],
                                    session["week"],
                                    session["year"],
                                    session["sequence"])
    
    # Ensure serial address isn't already allocated
    if (has_duplicate_serial(units_list, serial)):
        print(f'Serial number {serial} is already allocated in database. Fix session file to use an unclaimed serial')
        exit(1)
    
    # Make sure it's a valid assets folder
    if not validate_directory_path(session["assets_folder"]):
        print("Invalid assets directory - set session assets_folder key to a firmware release folder")
        exit(1)
    
    assets_path = os.path.abspath(session["assets_folder"])
    print(f'\n=================================== FINALIZING UNIT: {serial} WITH ASSETS IN {assets_path} ===================================')
    fw_release = os.path.basename(assets_path)
    esp_assets_path = f'{assets_path}/esp'
    copro_assets_path = f'{assets_path}/copro'

    if not args.skip_fuses:
        # burn the fuses
        write_fuses_cmd = f'''python burn-fuses.py --port {session["serial_device"]} --serial {serial} \
            --productId {session["product_id"]} \
            {'--no-confirm' if args.no_confirm else ''}'''

        return_code = os.system(write_fuses_cmd)
        if return_code != 0:
            print("Fuse-burning failed!")
            exit(1)

        # fuse-burning success, add to database
        unit = {
            "serial": serial,
            "date": datetime.datetime.now().strftime("%Y-%m-%d %H:%M"),
            "fw_version": fw_release
        }
        database["units"].append(unit)

        # Write database back to the JSON file
        with open(args.database, "w") as database_file:
            json.dump(database, database_file, indent=2)

        # Increment session file entries and save back to disk
        session["sequence"] = session["sequence"] + 1
        print(f'Next sequence: {session["sequence"]}')

        # Write the modified session data back to the JSON file
        with open(args.session, "w") as session_file:
            json.dump(session, session_file, indent=2)

    # Find the coprocessor firmware file that starts with "RS1Copro_CombinedFW_"
    copro_files = os.listdir(copro_assets_path)
    copro_firmware_file = None
    for file in copro_files:
        if file.startswith("RS1Copro_CombinedFW_") and file.endswith(".elf"):
            copro_firmware_file = file
            break
    if not copro_firmware_file:
        print("Could not find coprocessor firmware file starting with 'RS1Copro_CombinedFW_'")
        exit(1)

    # We need to extract the ESP32 firmware version from the app firmware file
    esp_files = os.listdir(esp_assets_path)
    esp_firmware_file = None
    for file in esp_files:
        if file.startswith("CR-" + session["fw_proj_name"] + "_App") and file.endswith(".bin"):
            esp_firmware_file = file
            break

    # extract the version from the filename
    esp_fw_ver = esp_firmware_file.split("_")[2][0:-4]

    # flash the combined bootloader + app firmware to the coprocessor
    copro_flash_cmd = f'{script_dir}/../../../../../pico/scripts/flash-elf.sh {copro_assets_path}/{copro_firmware_file}'
    return_code = os.system(copro_flash_cmd)
    if return_code != 0:
        print("Coprocessor firmware flashing failed!")
        exit(1)

    # create our flash command for esptool that points to our various partition assets
    # upate offsets if partition table is ever changed
    flash_cmd = f'''esptool.py -c esp32 -p {session["serial_device"]} -b 921600 --before=default_reset \
            --after=no_reset write_flash --flash_mode dio --flash_freq 80m --flash_size 8MB \
            0x1000 {esp_assets_path}/CR-{session["fw_proj_name"]}_Bootloader_{esp_fw_ver}.bin \
            0xe0000 {esp_assets_path}/CR-{session["fw_proj_name"]}_App_{esp_fw_ver}.bin \
            0xb000 {esp_assets_path}/CR-{session["fw_proj_name"]}_PartitionTable_{esp_fw_ver}.bin \
            0xc000 {esp_assets_path}/CR-{session["fw_proj_name"]}_OTAData_{esp_fw_ver}.bin'''

    return_code = os.system(flash_cmd)
    if return_code != 0:
        print("Programming failed!")
        exit(1)

    # restart and monitor
    monitor_cmd = f'''idf_monitor.py -p {session["serial_device"]} -b 921600 --toolchain-prefix xtensa-esp32-elf- --target esp32 \
        {esp_assets_path}/CR-{session["fw_proj_name"]}_App_{esp_fw_ver}.elf'''
    return_code = os.system(monitor_cmd)

    print(f'Finished flashing procedure for serial: {serial}')
