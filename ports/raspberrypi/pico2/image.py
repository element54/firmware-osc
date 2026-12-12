# SPDX-License-Identifier: GPL-3.0-or-later
#
# PlatformIO script (extra_scripts in platformio.ini): the files to flash
# and to update, made after linking, in the build folder.
#
# - install.uf2: the partition table (partitions.json) and the firmware in
#   partition A, flashed once in BOOTSEL mode to change a board to the A/B
#   layout (or to start afresh).
# - firmware.uf2, firmware.bin: the firmware as linked, for flashing by hand
#   (BOOTSEL drive, `pio run -t upload`). Kept at once, with or without the
#   partition table.
# - update.bin: the update image, which a host sends with UPDATE (OSRP
#   section 8): firmware.bin with the "try before you buy" flag in its
#   IMAGE_DEF. The boot ROM starts it once after the update, by a flash
#   update boot, and only again once the firmware has confirmed itself
#   (explicit buy); else the old one starts. Not for flashing by hand: on a
#   board without the partition table, or after a restart before it was
#   confirmed, the boot ROM does not start it.
#
# The first 4 KB of the image hold Arduino-Pico's IMAGE_DEF (its OTA stub
# comes first), which has no hash or signature that the flag would break.

import json
import os
import struct
import subprocess
import sys

Import("env")  # noqa: F821 (SCons)

PICOTOOL = os.path.join(
    env.PioPlatform().get_package_dir("tool-picotool-rp2040-earlephilhower") or "",  # noqa: F821
    "picotool",
)
PARTITIONS = os.path.join(env.subst("$PROJECT_DIR"), "partitions.json")  # noqa: F821

BLOCK_MARKER_START = 0xFFFFDED3
ITEM_IMAGE_TYPE = 0x42
IMAGE_TYPE_TBYB = 0x8000


def picotool(*args):
    subprocess.run([PICOTOOL, *args], check=True)


def size_of(text):
    """A size of partitions.json ("2024K") in bytes."""
    units = {"K": 1024, "M": 1024 * 1024}
    if text[-1] in units:
        return int(text[:-1]) * units[text[-1]]
    return int(text, 0)


def partition_size():
    """The smallest partition: the largest image an update can take."""
    with open(PARTITIONS) as f:
        table = json.load(f)
    return min(size_of(p["size"]) for p in table["partitions"])


def image_type_at(image):
    """Offset of the first IMAGE_DEF's IMAGE_TYPE item in the image's first
    4 KB, where the boot ROM looks."""
    for at in range(0, min(4096, len(image)) - 8, 4):
        (marker,) = struct.unpack_from("<I", image, at)
        if marker == BLOCK_MARKER_START and image[at + 4] == ITEM_IMAGE_TYPE and image[at + 5] == 1:
            return at + 4
    return None


def after_link(target, source, env):
    elf = target[0].get_abspath()
    build = os.path.dirname(elf)
    plain = os.path.join(build, "plain.uf2")
    table = os.path.join(build, "partitions.uf2")
    # The firmware, kept at once, in partition A after the table; the
    # absolute block works around erratum RP2350-E10 on drag and drop.
    picotool("uf2", "convert", "-t", "elf", elf, plain)
    picotool("partition", "create", PARTITIONS, table)
    picotool("uf2", "combine", table, plain, os.path.join(build, "install.uf2"),
             "--partition", "0", "--abs-block")
    os.remove(plain)
    os.remove(table)
    return 0


def make_update(target, source, env):
    path = target[0].get_abspath()
    with open(path, "rb") as f:
        image = bytearray(f.read())
    limit = partition_size()
    item = image_type_at(image)
    if item is None:
        sys.stderr.write("image.py: no IMAGE_DEF in the first 4 KB of %s\n" % path)
        return 1
    if len(image) > limit:
        sys.stderr.write("image.py: the image (%d bytes) is larger than a partition (%d bytes)\n"
                         % (len(image), limit))
        return 1
    flags, = struct.unpack_from("<H", image, item + 2)
    struct.pack_into("<H", image, item + 2, flags | IMAGE_TYPE_TBYB)
    with open(os.path.join(os.path.dirname(path), "update.bin"), "wb") as f:
        f.write(image)
    print("update.bin: %d bytes of %d (a partition)" % (len(image), limit))
    return 0


env.AddPostAction(  # noqa: F821
    "$BUILD_DIR/${PROGNAME}.elf",
    env.VerboseAction(after_link, "Making install.uf2"))  # noqa: F821
env.AddPostAction(  # noqa: F821
    "$BUILD_DIR/${PROGNAME}.bin",
    env.VerboseAction(make_update, "Making update.bin, flagged try before you buy"))  # noqa: F821
