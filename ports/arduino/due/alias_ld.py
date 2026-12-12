# SPDX-License-Identifier: GPL-3.0-or-later
#
# The update build is linked for the boot alias at address 0, where the
# SAM3X shows the flash bank it booted (GPNVM2), so that one image runs
# from either bank. The linker script is the Arduino core's own (flash.ld),
# with only the flash region changed: from 0x80000, 512 KB, to 0x0, 248 KB
# (the last 8 KB of each bank are no image's), and a check that the whole
# image fits. It is made in the build folder, so the core's file is neither
# copied nor changed.

import os
import re
import sys

Import("env")  # noqa: F821  (SCons)

framework = env.PioPlatform().get_package_dir("framework-arduino-sam")  # noqa: F821
source = os.path.join(
    framework, "variants", "arduino_due_x", "linker_scripts", "gcc", "flash.ld")
with open(source, encoding="utf-8") as f:
    script = f.read()

script, count = re.subn(
    r"rom \(rx\)\s*:\s*ORIGIN = 0x00080000, LENGTH = 0x00080000[^\n]*",
    "rom (rx)    : ORIGIN = 0x00000000, LENGTH = 0x0003E000 /* boot alias, 992 pages */",
    script)
if count != 1:
    sys.exit("alias_ld.py: the Arduino core's flash.ld has no flash region as expected")

# The initial values of the variables (.relocate) are loaded `AT (_etext)`,
# outside any region, so the linker would not see them pass the region's
# end (nor does PlatformIO's size check count them): check it here.
script += """
ASSERT(LOADADDR(.relocate) + SIZEOF(.relocate) <= ORIGIN(rom) + LENGTH(rom),
       "the image does not fit into 992 pages (248 KB)")
"""

build_dir = env.subst("$BUILD_DIR")  # noqa: F821
os.makedirs(build_dir, exist_ok=True)
target = os.path.join(build_dir, "flash_alias.ld")
with open(target, "w", encoding="utf-8") as f:
    f.write(script)

# Before the framework's script, which takes the board's ldscript if set.
env.BoardConfig().update("build.ldscript", target)  # noqa: F821
env.Replace(LDSCRIPT_PATH=target)  # noqa: F821
