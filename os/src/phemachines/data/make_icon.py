# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0
"""make_icon.py -- renders the launcher icon of the virtual machines app (a machine within a machine) to the Etesian design
language (https://language.etesian-design.com; see ../../../tools/icongen/icongen.py). Writes phemachines_icon.svg (the source),
phemachines_icon_tiny.svg (its SVG-Tiny form, made into phemachines_icon.mif, the registration's icon_file) and
phemachines_icon_preview.png. Run: py make_icon.py"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "tools", "icongen"))
import icongen  # noqa: E402
import mbm  # noqa: E402

if __name__ == "__main__":
    mbm.make_app_icon(HERE, "phemachines", "machine", icongen.ACCENTS["default"])
