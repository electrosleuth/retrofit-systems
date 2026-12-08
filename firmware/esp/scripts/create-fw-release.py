#!/usr/bin/env python3

# Create a firmware release package with all build artifacts needed for production programming
#       Eg: ./scripts/create-fw-release.py -p BA30 -c cr-ba30 -v v1.0.2 -o BA30/release

import argparse
import os
import shutil

def validate_directory_path(path):
    # Expand any user-tilde shortcuts
    expanded_path = os.path.expanduser(path)
    
    # Check if the path exists and is a directory
    if os.path.exists(expanded_path) and os.path.isdir(expanded_path):
        return expanded_path
    else:
        return None

def get_filename_from_asset_type(args, type):
    return f'CR-{project_name}_{type}_{args.version}.encbin'

# ======================== MAIN

if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument('-p', '--project', type=str, required=True,
        help="Name of top-level project")
    parser.add_argument('--compat', "-c", type=str, required=True,
      help="Compatibility string to include in header")
    parser.add_argument('-o', '--output', type=str, required=True,
        help="Path where folder for release will be generated")
    parser.add_argument('-v', '--version', type=str, required=True,
        help="Version string for this release")
    args = parser.parse_args()

    build_folder = os.path.abspath(f'{args.project}/build')
    proj_path = os.path.abspath(args.project)

    # delete any existing build folder
    if os.path.exists(build_folder):
        shutil.rmtree(build_folder)

    # get the initial directory
    initial_dir = os.getcwd()
    
    # temporrily change to the project directory
    os.chdir(proj_path)

    # remove any build in the root folder
    os.system(f'rm -rf build')
    
    # perform a clean build
    os.system(f'idf.py build')

    # change back to the original directory
    os.chdir(initial_dir)

    # Make sure it's a valid output folder
    if not validate_directory_path(args.output):
        print("Invalid output directory")
        exit(1)

    realease_folder = f'{os.path.abspath(args.output)}/{args.version}'

    if os.path.exists(realease_folder):
        print(f'Release folder already exists. Not overwriting release files - increment the version')
        exit(1)

    print(f'Creating {args.version} release in {realease_folder}')

    # Create the release folder
    os.makedirs(realease_folder, exist_ok=True)

    project_name = os.path.basename(args.project.rstrip(os.sep))

    # Copy over the flash encryption key
    aesKeySrcPath = f'{args.project}/assets/{project_name}_flash_enc_key_aes256.bin'
    aesKeyDestPath = f'{realease_folder}/{project_name}_flash_enc_key_aes256.bin'
    shutil.copy(aesKeySrcPath, aesKeyDestPath)

    fw_bin_path = f'{build_folder}/{project_name}.bin'
    ota_fw_file_name = f'CR-{project_name}_Firmware_{args.version}'

    # call the make-crbin.py script to encrypt the firmware binary and create the .crbin file
    cr_bin_cmd = f'python3 scripts/make-crbin.py -i {fw_bin_path} -o {realease_folder}/{ota_fw_file_name}.crbin -c {args.compat} -v {args.version}'
    os.system(cr_bin_cmd)

    # Create a .zip compressed file for the .crbin file
    zip_cmd = f'zip -j {realease_folder}/{ota_fw_file_name}.zip {realease_folder}/{ota_fw_file_name}.crbin'
    os.system(zip_cmd)

    # Encrypt the bootloader into the release folder
    enc_bl_cmd = f'espsecure.py encrypt_flash_data --keyfile {aesKeyDestPath} --address 0x1000 --output {realease_folder}/{get_filename_from_asset_type(args, "Bootloader")} {build_folder}/bootloader/bootloader.bin'
    os.system(enc_bl_cmd)

    # Encrypt the main app into the release folder
    enc_app_cmd = f'espsecure.py encrypt_flash_data --keyfile {aesKeyDestPath} --address 0xe0000 --output {realease_folder}/{get_filename_from_asset_type(args, "App")} {fw_bin_path}'
    os.system(enc_app_cmd)

    # Encrypt the partition table into the release folder
    enc_parttable_cmd = f'espsecure.py encrypt_flash_data --keyfile {aesKeyDestPath} --address 0xb000 --output {realease_folder}/{get_filename_from_asset_type(args, "PartitionTable")} {build_folder}/partition_table/partition-table.bin'
    os.system(enc_parttable_cmd)

    # Encrypt the initial OTA data into the release folder
    enc_otadata_cmd = f'espsecure.py encrypt_flash_data --keyfile {aesKeyDestPath} --address 0xc000 --output {realease_folder}/{get_filename_from_asset_type(args, "OTAData")} {build_folder}/ota_data_initial.bin'
    os.system(enc_otadata_cmd)

    # Copy over the ELF file for future debugging
    shutil.copy(f'{build_folder}/{project_name}.elf', f'{realease_folder}/CR-{project_name}_App_{args.version}.elf')
