# SPDX-License-Identifier: GPL-3.0-or-later
#
# PlatformIO script (extra_scripts in platformio.ini): the files to flash
# and to update, made after linking, in the build folder.
#
# - install.uf2: the partition table (partitions.json) and the firmware in
#   partition A, flashed once in BOOTSEL mode to change a board to the A/B
#   layout (or to start afresh). The firmware in it is not "try before you
#   buy": it is kept at once.
# - firmware.bin: the update image, which a host sends with UPDATE (OSRP
#   section 8). Its IMAGE_DEF carries the "try before you buy" flag: the
#   boot ROM starts it once after the update, and only again once the
#   firmware has confirmed itself (explicit buy); else the old one starts.
# - firmware.uf2: the same image as UF2 (BOOTSEL drive, picotool), for a
#   board with the A/B layout.
#
# The flag is set in the ELF file, so firmware.bin and firmware.uf2 carry
# it. The first 4 KB of the image hold Arduino-Pico's IMAGE_DEF (its OTA
# stub comes first), which has no hash or signature that the flag would
# break.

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

XIP_BASE = 0x10000000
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


def image_start_in_elf(elf):
    """File offset of the image's first byte (XIP_BASE) in the ELF file."""
    phoff, = struct.unpack_from("<I", elf, 0x1C)
    phentsize, phnum = struct.unpack_from("<HH", elf, 0x2A)
    for i in range(phnum):
        p_type, p_offset, _vaddr, p_paddr, p_filesz = struct.unpack_from(
            "<5I", elf, phoff + i * phentsize)
        if p_type == 1 and p_paddr <= XIP_BASE < p_paddr + p_filesz:
            return p_offset + XIP_BASE - p_paddr
    return None


def set_tbyb(path):
    with open(path, "rb") as f:
        elf = bytearray(f.read())
    start = image_start_in_elf(elf)
    item = image_type_at(elf[start:start + 4096]) if start is not None else None
    if item is None:
        sys.stderr.write("image.py: no IMAGE_DEF in the first 4 KB of %s\n" % path)
        return False
    flags_at = start + item + 2
    flags, = struct.unpack_from("<H", elf, flags_at)
    struct.pack_into("<H", elf, flags_at, flags | IMAGE_TYPE_TBYB)
    with open(path, "wb") as f:
        f.write(elf)
    return True


def after_link(target, source, env):
    elf = target[0].get_abspath()
    build = os.path.dirname(elf)
    plain = os.path.join(build, "plain.uf2")
    table = os.path.join(build, "partitions.uf2")
    # The image as linked, kept at once, in partition A after the table;
    # the absolute block works around erratum RP2350-E10 on drag and drop.
    picotool("uf2", "convert", "-t", "elf", elf, plain)
    picotool("partition", "create", PARTITIONS, table)
    picotool("uf2", "combine", table, plain, os.path.join(build, "install.uf2"),
             "--partition", "0", "--abs-block")
    os.remove(plain)
    os.remove(table)
    if not set_tbyb(elf):
        return 1
    picotool("uf2", "convert", "-t", "elf", elf, os.path.join(build, "firmware.uf2"))
    return 0


def check_image(target, source, env):
    path = target[0].get_abspath()
    with open(path, "rb") as f:
        image = f.read()
    limit = partition_size()
    item = image_type_at(image)
    if item is None or not struct.unpack_from("<H", image, item + 2)[0] & IMAGE_TYPE_TBYB:
        sys.stderr.write("image.py: %s has no IMAGE_DEF flagged try before you buy\n" % path)
        return 1
    if len(image) > limit:
        sys.stderr.write("image.py: the image (%d bytes) is larger than a partition (%d bytes)\n"
                         % (len(image), limit))
        return 1
    print("Update image: %d bytes of %d (a partition)" % (len(image), limit))
    return 0


env.AddPostAction(  # noqa: F821
    "$BUILD_DIR/${PROGNAME}.elf",
    env.VerboseAction(after_link, "Making install.uf2, flagging the image try before you buy"))  # noqa: F821
env.AddPostAction(  # noqa: F821
    "$BUILD_DIR/${PROGNAME}.bin",
    env.VerboseAction(check_image, "Checking the update image"))  # noqa: F821
