# SPDX-License-Identifier: GPL-3.0-or-later
#
# PlatformIO pre script (extra_scripts in the ports' platformio.ini): the
# firmware version, OSC_VERSION, from the file VERSION at the repository's
# root, the one place it is set (ESP-IDF and the host simulator read it
# too).

import os
import re
import sys

Import("env")  # noqa: F821  (SCons)

path = os.path.normpath(os.path.join(env.subst("$PROJECT_DIR"), "..", "..", "..", "VERSION"))  # noqa: F821
with open(path, encoding="utf-8") as f:
    version = f.read().strip()
if not re.fullmatch(r"\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?(\+[0-9A-Za-z.-]+)?", version):
    sys.exit("version.py: %s holds no SemVer version: %r" % (path, version))

env.Append(CPPDEFINES=[("OSC_VERSION", env.StringifyMacro(version))])  # noqa: F821
