#!/usr/bin/env python3
# Copyright 2026, Andrea Bernardi
# SPDX-License-Identifier: MIT
#
# make-bct.py <boot0.bin> <boot1.bin> <first16MB.bin> <u-boot.bin> <out-bct> <out-bl>
#
# Reference (host) version of what the installer does on the AC100: from the
# unit's own BCT (boot0, offset 0) make one that starts U-Boot from boot1
# offset 0 (block 128), keeping the unit's first bootloader as the fallback.
# Tegra 2 developer-mode BCT: AES-CMAC with the zero key over bytes 16..4080;
# bootloader hash = CMAC over the image padded with 0x80 then zeros to 16.
# The boot ROM sees boot0 | boot1 | user area as one space of 16 KB blocks.
import struct, sys
from cryptography.hazmat.primitives.cmac import CMAC
from cryptography.hazmat.primitives.ciphers import algorithms

BCT_SIZE = 4080
USED, BL0, BL_SIZE, HASH = 2704, 2708, 44, 28
BLOCK, PAGE = 16384, 512
LOAD = 0x108000


def cmac(data):
	c = CMAC(algorithms.AES(bytes(16)))
	c.update(data)
	return c.finalize()


def pad16(data):
	return data + b'\x80' + bytes(-(len(data) + 1) % 16) if len(data) % 16 else data


def check(bct, linear):
	if cmac(bct[16:BCT_SIZE]) != bct[:16]:
		return 'BCT signature'
	used = struct.unpack_from('<I', bct, USED)[0]
	for i in range(used):
		o = BL0 + BL_SIZE * i
		v, blk, pg, ln, ld, ep, at = struct.unpack_from('<7I', bct, o)
		data = linear[blk * BLOCK + pg * PAGE:][:ln]
		if cmac(pad16(data)) != bct[o + HASH:o + HASH + 16]:
			return 'bootloader %d hash' % i
	return None


boot0, boot1, user, uboot = (open(f, 'rb').read() for f in sys.argv[1:5])
old = boot0[:BCT_SIZE]
err = check(old, boot0 + boot1 + user)
if err:
	sys.exit('the BCT of this unit does not verify: ' + err)

padded = pad16(uboot)
blob = padded + bytes(-len(padded) % PAGE)
new = bytearray(old)
first = bytes(old[BL0:BL0 + BL_SIZE])
if struct.unpack_from('<7I', old, BL0)[1] == 128:
	# already ours: keep the fallback it has
	first = bytes(old[BL0 + BL_SIZE:BL0 + 2 * BL_SIZE])
struct.pack_into('<I', new, USED, 2)
struct.pack_into('<7I', new, BL0, 1, 128, 0, len(uboot), LOAD, LOAD, 0)
new[BL0 + HASH:BL0 + HASH + 16] = cmac(padded)
new[BL0 + BL_SIZE:BL0 + 2 * BL_SIZE] = first
new[0:16] = cmac(bytes(new[16:BCT_SIZE]))
sector = bytes(new) + boot0[BCT_SIZE:4096]

err = check(sector, sector + boot0[4096:] + blob + boot1[len(blob):] + user)
if err:
	sys.exit('the new BCT does not verify: ' + err)
open(sys.argv[5], 'wb').write(sector)
open(sys.argv[6], 'wb').write(blob)
print('ok: bootloader %d bytes, ends at boot1 + %#x' % (len(uboot), len(blob)))
