#!/usr/bin/env python3

import argparse
import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

# Generates a build package from a KiCad project containing Gerber zip, BOM, CPL, schematics PDF, and 3D model STEP file inside a release folder
# within the project directory.
# Example:
#       ./scripts/generate-build-package.py --project projects/pb1/parts/EPN-B204-BOB --version revB

def find_kicad_cli():
    configured_path = os.environ.get("KICAD_CLI")
    if configured_path:
        executable = shutil.which(os.path.expanduser(configured_path))
        if executable:
            return executable
        raise RuntimeError(f"KICAD_CLI does not point to an executable: {configured_path}")

    executable = shutil.which("kicad-cli")
    if executable:
        return executable

    if sys.platform == "darwin":
        application_roots = (Path("/Applications"), Path.home() / "Applications")
        for application_root in application_roots:
            candidates = [
                application_root / "KiCad" / "KiCad.app" / "Contents" / "MacOS" / "kicad-cli",
                application_root / "KiCad" / "kicad-cli",
            ]
            candidates.extend(
                application_root.glob("KiCad*/KiCad.app/Contents/MacOS/kicad-cli")
            )
            for candidate in candidates:
                if candidate.is_file() and os.access(candidate, os.X_OK):
                    return str(candidate)

    raise RuntimeError(
        "kicad-cli was not found. Add it to PATH or set the KICAD_CLI "
        "environment variable."
    )


def run_kicad(kicad_cli, *args):
    subprocess.run([kicad_cli, *args], check=True)


if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument('--project', "-p", type=str, required=True,
      help="Path to project folder")
    parser.add_argument('--version', "-v", type=str, required=True,
      help="Version string to be appended to file/folder names")
    parser.add_argument('--side', "-s", type=str, default="front",
      help="Specify assembly side {front|back|both} (defaults to front)")
    
    args = parser.parse_args()

    try:
        kicad_cli_bin = find_kicad_cli()
    except RuntimeError as error:
        parser.error(str(error))

    project_path = os.path.abspath(args.project)
    project_name = os.path.basename(args.project.rstrip(os.sep))

    # Validate the project path has a .kicad_sch and .kicad_pcb file with the project name
    pcb_file = f'{project_path}/{project_name}.kicad_pcb'
    schem_file = f'{project_path}/{project_name}.kicad_sch'

    if not os.path.isfile(pcb_file):
        print(f'PCB file does not exist: {pcb_file}')
        exit(1)
    if not os.path.isfile(schem_file):
        print(f'Schematic file does not exist: {schem_file}')
        exit(1)

    is_licensed_hardware = project_name.startswith(("EPN-B", "EPN-M", "EPN-W"))
    notice_file = os.path.join(project_path, "NOTICE.txt")
    hardware_license_file = os.path.join(os.path.dirname(project_path), "LICENSE.txt")
    if is_licensed_hardware:
        if not os.path.isfile(notice_file):
            print(f'Hardware notice does not exist: {notice_file}')
            exit(1)
        if not os.path.isfile(hardware_license_file):
            print(f'Hardware license does not exist: {hardware_license_file}')
            exit(1)

    package_name = project_name

    package_name_versioned = package_name + "_" + args.version
    package_path = f'{project_path}/release/{package_name_versioned}'

    # bail if the folder already exists
    if os.path.exists(package_path):
        print(f'Package folder already exists, not overriding existing artifacts in {package_path}')

        # return an error code to the shell
        exit(1)

    # create a new directory for the build package
    os.makedirs(package_path, exist_ok=True)

    if is_licensed_hardware:
        shutil.copyfile(notice_file, f'{package_path}/NOTICE.txt')
        shutil.copyfile(
            hardware_license_file,
            f'{package_path}/LICENSE-CERN-OHL-S-2.0.txt',
        )

    # create a temp folder where we'll add gerber files
    gerbers_tmp_dir = package_path + "/gerbertmp"
    os.makedirs(gerbers_tmp_dir, exist_ok=True)

    # call the kicad CLI in a shell to export the gerbers into the folder
    # Command: kicad-cli pcb export gerbers --output gerbers_tmp_dir pcb_file
    run_kicad(kicad_cli_bin, "pcb", "export", "gerbers", "--output", gerbers_tmp_dir, pcb_file)

    # call the CLI to export the drill files
    # Command: kicad-cli pcb export drill --output gerbers_tmp_dir pcb_file
    run_kicad(kicad_cli_bin, "pcb", "export", "drill", "--output", gerbers_tmp_dir, pcb_file)

    # create a zip object for the gerbers
    gerber_zip_path = f'{package_path}/{package_name_versioned}_Gerbers.zip'
    zip_obj = zipfile.ZipFile(gerber_zip_path, 'w')

    # iterate over all files in the folder
    for foldername, subfolders, filenames in os.walk(gerbers_tmp_dir):
        for filename in filenames:
            # create the full file path
            file_path = os.path.join(foldername, filename)
            # add the file to the zip file
            zip_obj.write(file_path, arcname=os.path.relpath(file_path, gerbers_tmp_dir))

    # close the ZipFile object
    zip_obj.close()

    # delete the gerber tmp dir
    shutil.rmtree(gerbers_tmp_dir)

    # Now we need to export the CPL position file(s)
    # Command: kicad-cli pcb export pos --output package_path pcb_file
    cpl_in_file = f'{package_path}/{project_name}_CPL_raw.csv'
    cpl_out_file = f'{package_path}/{package_name_versioned}_CPL.csv'
    run_kicad(
        kicad_cli_bin,
        "pcb", "export", "pos",
        "--output", cpl_in_file,
        "--side", args.side,
        "--units", "mm",
        "--format", "csv",
        pcb_file,
    )

    # now we need to fix the field names in the CPL file
    with open(cpl_in_file, 'r') as file:
        csv_string = file.read()
        csv_fixed = csv_string.replace("Ref,Val,Package,PosX,PosY,Rot,Side", "Designator,Val,Package,Mid X,Mid Y,Rotation,Layer")

        # save it to the build package dir
        with open(cpl_out_file, 'w') as wfile:
            wfile.write(csv_fixed)
    
    # delete the raw cpl file
    os.remove(cpl_in_file)

    # Next, export the STEP file
    # Command: kicad-cli pcb export step --output package_path pcb_file
    step_file = f'{package_path}/{package_name_versioned}_3DModel.step'
    run_kicad(kicad_cli_bin, "pcb", "export", "step", "--output", step_file, pcb_file)

    # Next, export our BOM file
    # Command: kicad-cli sch export bom --output package_path pcb_file
    bom_file = f'{package_path}/{package_name_versioned}_BOM.csv'
    run_kicad(
        kicad_cli_bin,
        "sch", "export", "bom",
        "--output", bom_file,
        "--fields", "Comment,Reference,Footprint,LCSC",
        "--group-by", "LCSC",
        "--ref-range-delimiter", "",
        "--exclude-dnp",
        schem_file,
    )

    # Replace the "Reference" field with "Designator"
    with open(bom_file, 'r') as file:
        csv_string = file.read()
        csv_fixed = csv_string.replace("Reference", "Designator")

        # save it to the build package dir
        with open(bom_file, 'w') as wfile:
            wfile.write(csv_fixed)
    
    # Next, export the schematic as a PDF
    # Command: kicad-cli sch export pdf --output package_path pcb_file
    schem_pdf_file = f'{package_path}/{package_name_versioned}_Schematic.pdf'
    run_kicad(kicad_cli_bin, "sch", "export", "pdf", "--output", schem_pdf_file, schem_file)

    print(f'Wrote build package to {package_path}')