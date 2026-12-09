#!/usr/bin/env python3

# Example usage:
#     ./scripts/create-rs1-release.py --version r2 --output ../fw_release/a208 

import json
import argparse
import os

if __name__ == "__main__":
    
    script_dir = os.path.dirname(os.path.realpath(__file__))

    parser = argparse.ArgumentParser()
    parser.add_argument('--output', "-o", type=str, required=True,
      help="Path where output files will be written")
    parser.add_argument('--version', "-v", type=str, required=True,
      help="Top-level version string to include in header")

    args = parser.parse_args()

    copro_assets_path = f"{args.output}/{args.version}/copro"
    esp_assets_path = f"{args.output}/{args.version}/esp"

    # build the coprocessor firmware and copy assets to our output folder
    os.system(f"python3 {script_dir}/../pico/projects/SquidCopro/scripts/make-release.py --output {copro_assets_path}")

    # build the ESP32 firmware and copy its aaets to our output folder
    os.system(f"python3 {script_dir}/../esp/projects/BlueSquid/scripts/create-fw-release.py --output {esp_assets_path}")

    # Find the coprocessor firmware file that starts with "RS1Copro_CombinedFW_"
    copro_files = os.listdir(copro_assets_path)
    copro_app_file = None
    for file in copro_files:
        if file.startswith("RS1Copro_AppFW_") and file.endswith(".bin"):
            copro_app_file = file
            break
    if not copro_app_file:
        print(f"Could not find coprocessor app firmware file in {copro_assets_path}")
        exit(1)
    
    # Extract the version from the filename, it will be of the form "RS1Copro_AppFW_vX.Y.bin"
    copro_ver = copro_app_file.split("_")[2][1:-4]
      
    # Find the ESP32 firmware file that starts with "RS1Copro_CombinedFW_"
    esp_files = os.listdir(esp_assets_path)
    esp_app_file = None
    for file in esp_files:
        if file.startswith("CR-BlueSquid_App_") and file.endswith(".bin"):
            esp_app_file = file
            break
    if not esp_app_file:
        print(f"Could not find ESP32 app firmware file in {esp_assets_path}")
        exit(1)
    
    # Extract the version from the filename, it will be of the form "RS1Copro_AppFW_vX.Y.bin"
    esp_ver = esp_app_file.split("_")[2][1:-4]

    os.system(f"python3 {script_dir}/make-crbin.py --compat cr-rs1 --version {args.version} "
              f"--pico-bin {copro_assets_path}/{copro_app_file} --pico-ver {copro_ver} --esp-bin {esp_assets_path}/{esp_app_file} --esp-ver {esp_ver} "
              f"--output {args.output}/{args.version}/rs1_ota_firmware_{args.version}.crbin")
