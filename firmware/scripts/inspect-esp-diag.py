#!/usr/bin/env python3

import json
import os
import argparse
import subprocess

# Inspect crash info and logs from a crash folder and run espcoredump.py to extract information from the core dump file
# Example:      ./scripts/inspect-esp-diag.py -i /tmp/diags-download-folder/crash-2 -r ~/fw_release/BA30

def main(crash_folder, release_folder):
    # Construct the path to the crash-info.json file
    json_file_path = os.path.join(crash_folder, 'crash-info.json')
    
    # Check if the file exists
    if not os.path.isfile(json_file_path):
        print(f"File not found: {json_file_path}")
        return
    
    # Open and read the JSON file
    with open(json_file_path, 'r') as file:
        data = json.load(file)
    
    print("\nCRASH INFO:\n")

    print(f'\tModel:\t\t\t{data.get("model", "")}')
    print(f'\tSerial Number:\t\t{data.get("serial", "")}')

    version = data.get('version', '')
    print(f'\tFW Version:\t\t{version}')

    print(f'\tLifetime crashes:\t{data.get("lifetc", "")}')
    print(f'\tCrash ID:\t\t{data.get("uuid", "")}')
    print(f'\tBin SHA:\t\t{data.get("binsha", "")}')
    print(f"\tCore dump corrupted:\t{data.get('cdcorrupt', '')}")
    
    # Extract the logs entry
    logs = data.get('logs', '')
    
    # Print the logs in a readable format
    print("\nLOGS:\n")
    print(logs.replace('\\n', '\n'))
    
    if not version:
        print("Version not found in JSON file.")
        return
    
    # Construct the path to the ELF file
    version_folder = f"v{version}"
    elf_file_name = f"CR-BA30_App_v{version}.elf"
    elf_file_path = os.path.join(release_folder, version_folder, elf_file_name)
    
    # Check if the ELF file exists
    if not os.path.isfile(elf_file_path):
        print(f"ELF file not found: {elf_file_path}")
        return
    
    # Construct the path to the core dump file
    core_file_path = os.path.join(crash_folder, 'dump.core')
    
    # Check if the core dump file exists
    if not os.path.isfile(core_file_path):
        print(f"Core dump file not found: {core_file_path}")
        return
    
    # Call the espcoredump.py command
    command = [
        'espcoredump.py', '--chip', 'esp32', 'info_corefile',
        '--core-format', 'raw', '--core', core_file_path, elf_file_path
    ]
    
    try:
        subprocess.run(command, check=True)
    except subprocess.CalledProcessError as e:
        print(f"Error running espcoredump.py: {e}")

if __name__ == "__main__":

    # Execute the shell command 'source ../esp/esp-idf/export.sh' to bring in the ESP environment and binaries
    os.system('source esp/esp-idf/export.sh')
    
    parser = argparse.ArgumentParser(description='Process crash folder and release folder.')
    parser.add_argument('--input', '-i', required=True, help='Path to the crash folder')
    parser.add_argument('--release_folder', '-r', required=True, help='Path to the release folder')
    
    args = parser.parse_args()
    main(args.input, args.release_folder)