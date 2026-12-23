#!/usr/bin/env python3

# Example usage:
#     ./scripts/build-rs1-fw-package.py --release r2 --output firmware/release

import argparse
import os
import subprocess
import sys

if __name__ == "__main__":
    script_dir = os.path.dirname(os.path.realpath(__file__))

    parser = argparse.ArgumentParser()
    parser.add_argument('--output', "-o", type=str, required=True,
      help="Path where output files will be written")
    parser.add_argument('--release', "-r", type=str, required=True,
      help="Top-level release string to include in header")

    args = parser.parse_args()

    output_path = os.path.abspath(args.output)
    release_folder_path = os.path.join(output_path, f"rs1_fw_{args.release}")
    ric_assets_path = os.path.join(release_folder_path, "ric")
    barb_assets_path = os.path.join(release_folder_path, "barb")
    ric_tmp_path = os.path.join(
        script_dir, "../pico/projects/ric_fw/build_release"
    )

    # build the RIC firmware and copy assets to our output folder
    subprocess.run([
        sys.executable,
        f"{script_dir}/../pico/projects/ric_fw/scripts/make-release.py",
        "--tmp",
        ric_tmp_path,
        "--output",
        ric_assets_path,
    ], check=True)

    # build the BARB firmware and copy its assets to our output folder
    subprocess.run([
        sys.executable,
        f"{script_dir}/../esp/projects/barb_fw/scripts/create-fw-release.py",
        "--output",
        barb_assets_path,
    ], check=True)

    # Find the RIC firmware file
    ric_files = os.listdir(ric_assets_path)
    ric_fw_file = None
    for file in ric_files:
        if file.startswith("ric_fw_app_only_v") and file.endswith(".bin"):
            ric_fw_file = file
            break
    if not ric_fw_file:
        print(f"Could not find RIC app firmware file in {ric_assets_path}")
        raise SystemExit(1)

    # Extract the version from the filename, which uses "ric_fw_only_vX.Y.bin"
    ric_ver = ric_fw_file.rsplit("_v", 1)[1][:-4]

    # Find the BARB firmware file
    barb_files = os.listdir(barb_assets_path)
    barb_fw_file = None
    for file in barb_files:
        if file.startswith("barb_fw_app_v") and file.endswith(".bin"):
            barb_fw_file = file
            break
    if not barb_fw_file:
        print(f"Could not find BARB app firmware file in {barb_assets_path}")
        raise SystemExit(1)

    # Extract the BARB version from the release filename
    barb_ver = barb_fw_file.rsplit("_v", 1)[1][:-4]

    subprocess.run([
        sys.executable,
        f"{script_dir}/make-rsbin.py",
        "--compat", "es-rs1",
        "--version", args.release,
        "--ric-bin", f"{ric_assets_path}/{ric_fw_file}",
        "--ric-ver", ric_ver,
        "--barb-bin", f"{barb_assets_path}/{barb_fw_file}",
        "--barb-ver", barb_ver,
        "--output", f"{release_folder_path}/rs1_ota_fw_{args.release}.rsbin",
    ], check=True)
