#!/usr/bin/env python3

from pathlib import Path
import subprocess
import sys
import tkinter as tk
from tkinter import filedialog, messagebox

REPOSITORY_ROOT = Path(__file__).resolve().parent.parent
PROJECTS_DIRECTORY = REPOSITORY_ROOT / "projects"
PACKAGE_SCRIPT = Path(__file__).with_name("generate-build-package.py")

# Function to browse and select a folder
def browse_folder():
    if PROJECTS_DIRECTORY.is_dir():
        folder_selected = filedialog.askdirectory(initialdir=PROJECTS_DIRECTORY)
    else:
        folder_selected = filedialog.askdirectory()
    
    folder_entry.delete(0, tk.END)  # Clear the entry box
    folder_entry.insert(0, folder_selected)

# Function to call the external Python script
def generate():
    folder_path = folder_entry.get()
    version_string = version_entry.get()
    pcb_side = pcb_side_var.get()

    if not folder_path:
        messagebox.showwarning("Input Error", "Please select a folder.")
        return
    if not version_string:
        messagebox.showwarning("Input Error", "Please enter a version string.")
        return

    try:
        # Capture stdout and stderr when running the script
        result = subprocess.run(
            [sys.executable, str(PACKAGE_SCRIPT), "--project", folder_path, "--version", version_string, "--side", pcb_side],
            capture_output=True, text=True, check=True
        )
        messagebox.showinfo("Success", f"{result.stdout}")  # Display stdout if script runs successfully
    except subprocess.CalledProcessError as e:
        # Display the stderr in the message box if there's an error
        messagebox.showerror("Error", f"FAILED: {e.stdout}{e.stderr}")

# Set up the GUI
root = tk.Tk()
root.title("Electrosleuth PCB Package Generator")

# Add a title label at the top
title_label = tk.Label(root, text="Electrosleuth KiCad Build Package Exporter", font=("Helvetica", 16, "bold"))
title_label.pack(pady=10)

# Folder selection
folder_label = tk.Label(root, text="Select KiCad Project Folder:")
folder_label.pack(pady=5)
folder_entry = tk.Entry(root, width=50)
folder_entry.pack(pady=5)
browse_button = tk.Button(root, text="Browse", command=browse_folder)
browse_button.pack(pady=5)

# Version string input
version_label = tk.Label(root, text="Enter Build Revision String for Package:")
version_label.pack(pady=5)

# Adjust width of version entry box to half the window width
version_entry = tk.Entry(root, width=25)  # Make it narrower
version_entry.pack(pady=5)

# Generate button
generate_button = tk.Button(root, text="Generate Build Package", command=generate)
generate_button.pack(pady=20)

# Add a dropdown selector to choose PCB side to export. Top, bottom, or both
pcb_side_label = tk.Label(root, text="Select PCB Side to Export:")
pcb_side_label.pack(pady=5)

pcb_side_var = tk.StringVar(root)
pcb_side_var.set("both")  # Set default value

pcb_side_dropdown = tk.OptionMenu(root, pcb_side_var, "front", "back", "both")
pcb_side_dropdown.pack(pady=5)


# Start the GUI loop
root.mainloop()
