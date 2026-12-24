#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Helpers for capture-laptop.sh on the Linux live system (read only).

	laptop-tools.py msr
		Power and frequency MSRs of every CPU (/dev/cpu/N/msr, needs the
		msr module). AMD: HWCR, P-state limits and definitions, CPPC.
		Intel: platform info, HWP, energy bias, package C-state limit.
	laptop-tools.py pciconf
		The configuration space of every PCI device, all 4096 bytes, as
		hex lines; lines with only zeros are left out. The device serial
		number (often made from a network address) is not printed.
	laptop-tools.py record --mode touch|keys --seconds S --out DIR
		Records input for S seconds. touch: every hidraw node of a
		digitizer (touchpad, touch screen) as raw reports, and every
		evdev pointer (touchpad, TrackPoint, mouse, touch screen) as
		events. keys: evdev devices with brightness, volume or switch
		keys; a frame holding any other key is dropped, so no typing is
		recorded.
	laptop-tools.py kmsg FILE
		Copies /dev/kmsg to FILE until killed. When the kernel overwrote
		records before they were read (EPIPE, e.g. while user space is
		frozen for a sleep), it writes a "# lost" line and goes on; cat
		stops there (first laptop capture, 14 Dec 2026).
	laptop-tools.py wait-lid --state closed|open --timeout S
		Waits for the lid (/proc/acpi/button/lid/*/state); exit 1 on
		timeout, 2 when there is no lid.
"""

import argparse
import glob
import os
import select
import struct
import sys
import time

AMD_MSRS = [
	("HWCR", 0xc0010015), ("PSTATE_CUR_LIMIT", 0xc0010061),
	("PSTATE_CTL", 0xc0010062), ("PSTATE_STATUS", 0xc0010063),
] + [("PSTATE_DEF%d" % i, 0xc0010064 + i) for i in range(8)] + [
	("CPPC_CAP1", 0xc00102b0), ("CPPC_ENABLE", 0xc00102b1),
	("CPPC_CAP2", 0xc00102b2), ("CPPC_REQ", 0xc00102b3),
	("CPPC_STATUS", 0xc00102b4),
	("TSC", 0x10), ("CSTATE_BASE", 0xc0010073), ("CPU_MISC", 0xc0010292),
	("CSTATE_POLICY", 0xc0010296), ("CSTATE_CONFIG", 0xc0010297),
] + [("MTRR_DEF_TYPE", 0x2ff), ("PAT", 0x277)]
INTEL_MSRS = [
	("PLATFORM_INFO", 0xce), ("PKG_CST_CONFIG_CONTROL", 0xe2),
	("PERF_CTL", 0x199), ("MISC_ENABLE", 0x1a0), ("MISC_PWR_MGMT", 0x1aa),
	("ENERGY_PERF_BIAS", 0x1b0), ("POWER_CTL", 0x1fc),
	("PKG_POWER_LIMIT", 0x610), ("PM_ENABLE", 0x770),
	("HWP_CAPABILITIES", 0x771), ("HWP_REQUEST_PKG", 0x772),
	("HWP_REQUEST", 0x774),
	("TSC", 0x10), ("TSC_ADJUST", 0x3b), ("PKG_C3_RESIDENCY", 0x3f8),
	("PKG_C6_RESIDENCY", 0x3f9), ("PKG_C7_RESIDENCY", 0x3fa),
	("PKG_C2_RESIDENCY", 0x60d), ("PKG_C8_RESIDENCY", 0x630),
	("PKG_C9_RESIDENCY", 0x631), ("PKG_C10_RESIDENCY", 0x632),
	("CORE_C6_RESIDENCY", 0x3fd), ("CORE_C7_RESIDENCY", 0x3fe),
	("MTRR_DEF_TYPE", 0x2ff), ("PAT", 0x277),
]
# Read on every CPU; the rest only on CPU 0.
PER_CPU = {"CPPC_CAP1", "CPPC_REQ", "CPPC_ENABLE", "HWP_CAPABILITIES",
	"HWP_REQUEST", "PSTATE_CTL", "ENERGY_PERF_BIAS", "PERF_CTL",
	"TSC", "TSC_ADJUST", "CSTATE_BASE", "CSTATE_POLICY", "CSTATE_CONFIG",
	"CORE_C6_RESIDENCY", "CORE_C7_RESIDENCY", "PKG_CST_CONFIG_CONTROL",
	"MTRR_DEF_TYPE", "PAT"}


def cmd_msr(_args):
	with open("/proc/cpuinfo") as f:
		amd = "AuthenticAMD" in f.read(4096)
	table = AMD_MSRS if amd else INTEL_MSRS
	cpus = sorted(int(p.split("/")[-2]) for p in glob.glob("/dev/cpu/*/msr"))
	if not cpus:
		print("no /dev/cpu/*/msr (modprobe msr)")
		return 1
	for cpu in cpus:
		try:
			fd = os.open("/dev/cpu/%d/msr" % cpu, os.O_RDONLY)
		except OSError as e:
			print("cpu %d: %s" % (cpu, e))
			continue
		for name, addr in table:
			if cpu != 0 and name not in PER_CPU:
				continue
			try:
				v = struct.unpack("<Q", os.pread(fd, 8, addr))[0]
				print("cpu%-3d %-22s 0x%08x = 0x%016x" % (cpu, name, addr, v))
			except OSError:
				print("cpu%-3d %-22s 0x%08x = unreadable" % (cpu, name, addr))
		os.close(fd)
	return 0


def without_serial(config):
	"""Configuration space with the Device Serial Number capability (3) of
	its extended part set to zero."""
	data = bytearray(config)
	at = 0x100
	seen = set()
	while 0x100 <= at <= len(data) - 4 and at not in seen:
		seen.add(at)
		header = struct.unpack_from("<I", data, at)[0]
		if header in (0, 0xffffffff):
			break
		if header & 0xffff == 3:
			data[at + 4:at + 12] = bytes(len(data[at + 4:at + 12]))
		at = header >> 20 & 0xffc
	return bytes(data)


def cmd_pciconf(_args):
	for path in sorted(glob.glob("/sys/bus/pci/devices/*")):
		print("== %s" % os.path.basename(path))
		try:
			with open(path + "/config", "rb") as f:
				data = without_serial(f.read())
		except OSError as e:
			print(e)
			continue
		for off in range(0, len(data), 16):
			if any(data[off:off + 16]):
				print("%03x %s" % (off, data[off:off + 16].hex(" ")))
	return 0


def bits(path):
	"""A sysfs capability bitmap ("abs", "key", ...) as an integer."""
	try:
		with open(path) as f:
			words = f.read().split()
	except OSError:
		return 0
	v = 0
	for w in words:
		v = (v << 64) | int(w, 16)
	return v


def has(bitmap, n):
	return (bitmap >> n) & 1


def sysfs_name(path):
	try:
		with open(path) as f:
			return f.read().strip()
	except OSError:
		return "?"


def hidraw_is_digitizer(node):
	"""True for a touchpad or touch screen: Usage Page Digitizer (0x0d)
	with a Touch Screen (0x04) or Touch Pad (0x05) application."""
	name = os.path.basename(node)
	try:
		with open("/sys/class/hidraw/%s/device/report_descriptor" % name,
				"rb") as f:
			d = f.read()
	except OSError:
		return False
	return b"\x05\x0d\x09\x05" in d or b"\x05\x0d\x09\x04" in d


def hidraw_name(node):
	name = os.path.basename(node)
	try:
		with open("/sys/class/hidraw/%s/device/uevent" % name) as f:
			for line in f:
				if line.startswith("HID_NAME="):
					return line.strip()[9:]
	except OSError:
		pass
	return "?"


EV_SYN, EV_KEY, EV_REL, EV_ABS, EV_MSC, EV_SW = 0, 1, 2, 3, 4, 5
KEY_WANTED = {113: "MUTE", 114: "VOLUMEDOWN", 115: "VOLUMEUP",
	224: "BRIGHTNESSDOWN", 225: "BRIGHTNESSUP", 227: "SWITCHVIDEOMODE",
	243: "BRIGHTNESS_CYCLE", 244: "BRIGHTNESS_AUTO", 248: "MICMUTE",
	431: "DISPLAYTOGGLE", 0x1d0: "FN", 0x2f0: "BRIGHTNESS_MIN",
	0x2f1: "BRIGHTNESS_MAX", 0x247: "ROTATE_LOCK_TOGGLE"}
EVENT = struct.Struct("llHHi")


def cmd_record(args):
	os.makedirs(args.out, exist_ok=True)
	nodes = []	# (fd, kind, name, out file)
	if args.mode == "touch":
		for node in sorted(glob.glob("/dev/hidraw*")):
			if hidraw_is_digitizer(node):
				nodes.append((node, "hidraw", hidraw_name(node)))
	for node in sorted(glob.glob("/dev/input/event*")):
		base = "/sys/class/input/%s/device" % os.path.basename(node)
		absb, relb, keyb, swb = (bits(base + "/capabilities/" + c)
			for c in ("abs", "rel", "key", "sw"))
		if args.mode == "touch":
			want = has(absb, 0x35) or has(relb, 0) or has(absb, 0)
			want = want and not has(keyb, 30)	# not a keyboard (KEY_A)
		else:
			want = any(has(keyb, k) for k in (113, 114, 115, 224, 225, 248)) \
				or swb != 0
		if want:
			nodes.append((node, "evdev", sysfs_name(base + "/name")))
	opened = []
	with open(os.path.join(args.out, "devices.txt"), "w") as idx:
		for i, (node, kind, name) in enumerate(nodes):
			try:
				fd = os.open(node, os.O_RDONLY | os.O_NONBLOCK)
			except OSError as e:
				idx.write("%s %s %s: %s\n" % (node, kind, name, e))
				continue
			fn = "%d-%s-%s.txt" % (i, kind, os.path.basename(node))
			out = open(os.path.join(args.out, fn), "w")
			out.write("# %s %s %s\n" % (node, kind, name))
			idx.write("%s %s %s -> %s\n" % (node, kind, name, fn))
			opened.append([fd, kind, out, []])
			print("recording %s (%s)" % (name, kind))
	t0 = time.monotonic()
	end = t0 + args.seconds
	fds = {o[0]: o for o in opened}
	dropped = 0
	while fds:
		left = end - time.monotonic()
		if left <= 0:
			break
		ready, _, _ = select.select(list(fds), [], [], min(left, 0.5))
		for fd in ready:
			o = fds[fd]
			try:
				data = os.read(fd, 4096)
			except BlockingIOError:
				continue
			except OSError:
				del fds[fd]
				continue
			t = time.monotonic() - t0
			if o[1] == "hidraw":
				o[2].write("%.6f %s\n" % (t, data.hex()))
				continue
			for off in range(0, len(data) - EVENT.size + 1, EVENT.size):
				_s, _us, typ, code, val = EVENT.unpack_from(data, off)
				o[3].append((t, typ, code, val))
				if typ != EV_SYN or code != 0:
					continue
				frame, o[3] = o[3], []
				if args.mode == "keys" and any(e[1] == EV_KEY
						and e[2] not in KEY_WANTED for e in frame):
					dropped += 1
					continue
				for (ft, ftyp, fcode, fval) in frame:
					o[2].write("%.6f %d %d %d\n" % (ft, ftyp, fcode, fval))
	for o in opened:
		o[2].close()
		os.close(o[0])
	if dropped:
		with open(os.path.join(args.out, "devices.txt"), "a") as idx:
			idx.write("frames with other keys dropped: %d\n" % dropped)
	print("recorded %.0f s from %d devices" % (args.seconds, len(opened)))
	return 0


def cmd_kmsg(args):
	fd = os.open("/dev/kmsg", os.O_RDONLY)
	with open(args.file, "a", buffering=1) as out:
		while True:
			try:
				rec = os.read(fd, 8192)
			except BrokenPipeError:
				out.write("# lost: the kernel overwrote records before they "
					"were read\n")
				continue
			except InterruptedError:
				continue
			if not rec:
				break
			out.write(rec.decode("utf-8", "replace"))
	return 0


def cmd_wait_lid(args):
	files = glob.glob("/proc/acpi/button/lid/*/state")
	if not files:
		print("no lid")
		return 2
	end = time.monotonic() + args.timeout
	while time.monotonic() < end:
		with open(files[0]) as f:
			if args.state in f.read():
				print("lid %s" % args.state)
				return 0
		time.sleep(0.2)
	print("lid not %s after %d s" % (args.state, args.timeout))
	return 1


def main():
	p = argparse.ArgumentParser()
	sub = p.add_subparsers(dest="cmd", required=True)
	sub.add_parser("msr")
	sub.add_parser("pciconf")
	r = sub.add_parser("record")
	r.add_argument("--mode", choices=("touch", "keys"), required=True)
	r.add_argument("--seconds", type=float, default=25)
	r.add_argument("--out", required=True)
	k = sub.add_parser("kmsg")
	k.add_argument("file")
	w = sub.add_parser("wait-lid")
	w.add_argument("--state", choices=("closed", "open"), default="closed")
	w.add_argument("--timeout", type=int, default=90)
	a = p.parse_args()
	return {"msr": cmd_msr, "pciconf": cmd_pciconf, "record": cmd_record, "kmsg": cmd_kmsg,
		"wait-lid": cmd_wait_lid}[a.cmd](a)


if __name__ == "__main__":
	sys.exit(main())
