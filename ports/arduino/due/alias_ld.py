# SPDX-License-Identifier: GPL-3.0-or-later
#
# The update build is linked for the boot alias at address 0, where the
# SAM3X shows the flash bank it booted (GPNVM2), so that one image runs
# from either bank. The linker script is the Arduino core's own (flash.ld),
# with only the flash region changed: from 0x80000, 512 KB, to 0x0, the
# bank less its last OSC_RESERVED_PAGES (build_flags in platformio.ini, as
# for the firmware: no image reaches them), and a check that the whole
# image fits. It is made in the build folder, so the core's file is neither
# copied nor changed. It also sets the size PlatformIO checks the image
# against.

import os
import re
import sys

Import("env")  # noqa: F821  (SCons)

framework = env.PioPlatform().get_package_dir("framework-arduino-sam")  # noqa: F821
source = os.path.join(
    framework, "variants", "arduino_due_x", "linker_scripts", "gcc", "flash.ld")
with open(source, encoding="utf-8") as f:
    script = f.read()

# The SAM3X8E's flash (eefc.hpp): banks of 1024 pages of 256 bytes.
PAGE_SIZE = 256
BANK_PAGES = 1024

defines = dict(
    d if isinstance(d, (list, tuple)) else (d, None)
    for d in env.ParseFlags(env.get("BUILD_FLAGS"))["CPPDEFINES"])  # noqa: F821
if "OSC_RESERVED_PAGES" not in defines:
    sys.exit("alias_ld.py: platformio.ini sets no OSC_RESERVED_PAGES")
image_pages = BANK_PAGES - int(defines["OSC_RESERVED_PAGES"])
image_size = image_pages * PAGE_SIZE

script, count = re.subn(
    r"rom \(rx\)\s*:\s*ORIGIN = 0x00080000, LENGTH = 0x00080000[^\n]*",
    "rom (rx)    : ORIGIN = 0x00000000, LENGTH = 0x%08X /* boot alias, %d pages */"
    % (image_size, image_pages),
    script)
if count != 1:
    sys.exit("alias_ld.py: the Arduino core's flash.ld has no flash region as expected")

# The initial values of the variables (.relocate) are loaded `AT (_etext)`,
# outside any region, so the linker would not see them pass the region's
# end (nor does PlatformIO's size check count them): check it here.
script += """
ASSERT(LOADADDR(.relocate) + SIZEOF(.relocate) <= ORIGIN(rom) + LENGTH(rom),
       "the image does not fit into %d pages")
""" % image_pages

build_dir = env.subst("$BUILD_DIR")  # noqa: F821
os.makedirs(build_dir, exist_ok=True)
target = os.path.join(build_dir, "flash_alias.ld")
with open(target, "w", encoding="utf-8") as f:
    f.write(script)

# Before the framework's script, which takes the board's ldscript if set.
env.BoardConfig().update("build.ldscript", target)  # noqa: F821
env.Replace(LDSCRIPT_PATH=target)  # noqa: F821
env.BoardConfig().update("upload.maximum_size", image_size)  # noqa: F821
