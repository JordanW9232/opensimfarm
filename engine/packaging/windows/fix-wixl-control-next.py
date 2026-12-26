#!/usr/bin/env python3
"""Finish the dialog tab loops that wixl leaves incomplete in the MSI.

wixl only links Bitmap, CheckBox, Edit, PushButton and RadioButtonGroup controls when it
builds Control.Control_Next.  Windows Installer rejects a dialog whose interactive controls
are not all in that loop (error 2834), so add the PathEdit, DirectoryCombo and DirectoryList
controls of the folder dialogs after wixl has built the package.

Usage: fix-wixl-control-next.py PACKAGE.msi
Needs msiinfo and msibuild from msitools on PATH.
"""
import csv
import io
import os
import subprocess
import sys

if len(sys.argv) != 2:
    raise SystemExit("usage: fix-wixl-control-next.py PACKAGE.msi")

MSI = sys.argv[1]
MSIINFO = os.environ.get("MSIINFO", "msiinfo")
MSIBUILD = os.environ.get("MSIBUILD", "msibuild")


def export(table):
    out = subprocess.check_output([MSIINFO, "export", MSI, table], text=True)
    return list(csv.reader(io.StringIO(out), delimiter="\t"))


def sql(query):
    result = subprocess.run([MSIBUILD, MSI, "-q", query], text=True, capture_output=True)
    if result.returncode:
        raise SystemExit(f"msibuild failed: {query}: {result.stdout} {result.stderr}")


def quote(value):
    return value.replace("'", "''")


rows = export("Control")
header = rows[0]
controls = {}
for row in rows[3:]:
    if len(row) < len(header) - 1:
        continue
    record = dict(zip(header, row))
    controls.setdefault(record["Dialog_"], {})[record["Control"]] = record

# Start at each dialog's existing Control_First (BannerBitmap) and include every control
# that can take focus.  Static Text and Line controls stay out of the loop.
cycles = {
    "InstallDirDlg": ["BannerBitmap", "Folder", "ChangeFolder", "Back", "Next", "Cancel"],
    "BrowseDlg": ["BannerBitmap", "PathEdit", "DirectoryCombo", "Up", "NewFolder",
                  "DirectoryList", "OK", "Cancel"],
    "GameBrowseDlg": ["BannerBitmap", "PathEdit", "DirectoryCombo", "Up", "NewFolder",
                      "DirectoryList", "OK", "Cancel"],
    "GameDirDlg": ["BannerBitmap", "GameDir", "ChangeFolder", "Back", "Next", "Cancel"],
}

for dialog, order in cycles.items():
    for index, control in enumerate(order):
        if control not in controls.get(dialog, {}):
            raise SystemExit(f"missing control {dialog}/{control}")
        next_control = order[(index + 1) % len(order)]
        sql(
            "UPDATE `Control` SET `Control_Next`='%s' "
            "WHERE `Dialog_`='%s' AND `Control`='%s'"
            % (quote(next_control), quote(dialog), quote(control))
        )

print(f"patched dialog tab loops in {MSI}")
