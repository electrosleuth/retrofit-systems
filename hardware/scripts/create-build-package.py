#!/usr/bin/env python3

import argparse
import os
from pathlib import Path
import fnmatch
import shutil
import zipfile

# Generates a build package from the raw files exported from Kicad. Currently targets just JLCPCB manufacturing
# Expects you have done 3 things in the GUI:
#   1) Export BOM using `generate_jlcpb_bom` script in Schematic Editor: Tools -> Generate Bill of Materials
#   2) Export gerbers + drill files from PCB Editor: File -> Plot. Leave folder paths blank (created in root project dir)
#   3) Export Footprint position file from PCB Editor: File -> Fabrication Outputs -> Footprint Position (.pos) File
#   4) Export Schematic as PDF: File -> Plot -> PDF
# Example:
#       ./scripts/create-build-package.py --project projects/CM5908LCDBoard --rename ES-DA10 --version revJ

if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument('--project', "-p", type=str, required=True,
      help="Path to project folder")
    parser.add_argument('--rename', "-r", type=str,
      help="Optionally rename files from the project name to a different name")
    parser.add_argument('--version', "-v", type=str, required=True,
      help="Version string to be appended to file/folder names")
    parser.add_argument('--side', "-s", type=str, default="top",
      help="Specify assembly side {top|bottom|both} (defaults to top)")
    
    args = parser.parse_args()

    project_path = f'{Path.cwd()}/{args.project}'
    project_name = os.path.basename(args.project.rstrip(os.sep))
    
    # check that all the required files are there first
    if args.side == "both":
        cpl_input_path1 = f'{project_path}/{project_name}-all-pos.csv'
        if not os.path.isfile(cpl_input_path1):
            print(f'CPL file does not exist: {cpl_input_path1}')
            exit
    else:
      cpl_input_path1 = f'{project_path}/{project_name}-{args.side}.pos'
      if not os.path.isfile(cpl_input_path1):
          print(f'CPL file does not exist: {cpl_input_path1}')
          exit
    
    bom_input_path = f'{project_path}/{project_name}.csv'
    if not os.path.isfile(bom_input_path):
        print(f'BOM file does not exist: {bom_input_path}')
        exit
      
    schem_input_path = f'{project_path}/{project_name}.pdf'
    if not os.path.isfile(schem_input_path):
        print(f'Schematic PDF file does not exist: {schem_input_path}')
        exit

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

    package_name = args.rename if args.rename else project_name

    package_name_versioned = package_name + "_" + args.version

    # create a new directory for the build package
    package_path = f'{project_path}/release/{package_name_versioned}'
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

    # add all the .gbr and .drl files in the project folder
    gerber_extensions = ["gbr", "drl"]
    for extension in gerber_extensions:
        for file in os.listdir(project_path):
            if fnmatch.fnmatch(file, f'*.{extension}'):
                filename = os.path.basename(file)
                renamed_filename = filename.replace(project_name, package_name_versioned)
                shutil.copy(f'{project_path}/{file}', f'{gerbers_tmp_dir}/{renamed_filename}')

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

    # now we need to fix the field names in the CPL file
    with open(cpl_input_path1, 'r') as file:
        csv_string = file.read()
        csv_fixed = csv_string.replace("Ref,Val,Package,PosX,PosY,Rot,Side", "Designator,Val,Package,Mid X,Mid Y,Rotation,Layer")

        # save it to the build package dir
        cpl_output_path = f'{package_path}/{package_name_versioned}_CPL.csv'
        with open(cpl_output_path, 'w') as file:
            file.write(csv_fixed)

    # copy our JLCPCB BOM
    shutil.copy(bom_input_path, f'{package_path}/{package_name_versioned}_JLCBOM.csv')

    # copy our schematic PDF
    shutil.copy(schem_input_path, f'{package_path}/{package_name_versioned}_Schematic.pdf')

    print(f'Wrote build package to {package_path}')