#!/usr/bin/env python3

# Create a firmware release package with all build artifacts needed for production programming
#       Eg: ./scripts/create-fw-release.py -v v1.0.2 -o release_build

import argparse
import json
import os
import shutil
import subprocess


def get_filename_from_asset_type(version, type):
    return f'{project_name}_{type}_{version}.bin'


def get_idf_environment(export_script):
    if not os.path.isfile(export_script):
        raise FileNotFoundError(f"ESP-IDF export script not found: {export_script}")

    result = subprocess.run(
        ["bash", "-c", 'source "$1" >&2 && env -0', "bash", export_script],
        check=True,
        stdout=subprocess.PIPE,
    )

    environment = {}
    for item in result.stdout.split(b"\0"):
        key, separator, value = item.partition(b"=")
        if separator:
            environment[os.fsdecode(key)] = os.fsdecode(value)
    return environment


# ======================== MAIN

if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument('-o', '--output', type=str, required=True,
        help="Path where folder for release will be generated")
    args = parser.parse_args()

    script_dir = os.path.dirname(os.path.realpath(__file__))

    # project name is the name of the folder 2 levels up
    project_name = os.path.basename(os.path.abspath(f'{script_dir}/..'))

    # proj path is 1 up from script dir
    proj_path = os.path.abspath(f'{script_dir}/../')
    build_folder = os.path.abspath(f'{proj_path}/build')
    idf_export_script = os.path.abspath(f'{proj_path}/../../esp-idf/export.sh')
    idf_environment = get_idf_environment(idf_export_script)

    # delete any existing build folder
    if os.path.exists(build_folder):
        shutil.rmtree(build_folder)

    # perform a clean build
    subprocess.run(["idf.py", "build"], cwd=proj_path, env=idf_environment, check=True)

    with open(f'{build_folder}/project_description.json', encoding='utf-8') as description_file:
        project_description = json.load(description_file)
    version = 'v' + project_description['project_version']
    print(f'Extracted firmware version: {version}')

    release_folder = f'{os.path.abspath(args.output)}'

    if os.path.exists(release_folder):
        print(f'Release folder already exists. Not overwriting release files - increment the version')
        raise SystemExit(1)

    print(f'Creating {version} release in {release_folder}')

    # Create the release folder
    os.makedirs(release_folder, exist_ok=True)

    fw_bin_path = f'{build_folder}/{project_name}.bin'

    # copy over all partition assets
    shutil.copy(f'{build_folder}/bootloader/bootloader.bin', f'{release_folder}/{get_filename_from_asset_type(version, "bootloader")}')
    shutil.copy(fw_bin_path, f'{release_folder}/{get_filename_from_asset_type(version, "app")}')
    shutil.copy(f'{build_folder}/partition_table/partition-table.bin', f'{release_folder}/{get_filename_from_asset_type(version, "partition_table")}')
    shutil.copy(f'{build_folder}/ota_data_initial.bin', f'{release_folder}/{get_filename_from_asset_type(version, "ota_data")}')

    # Copy over the ELF file for future debugging
    shutil.copy(f'{build_folder}/{project_name}.elf', f'{release_folder}/{project_name}_{version}.elf')
