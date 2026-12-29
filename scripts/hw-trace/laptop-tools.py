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
	laptop-tools.py record --mode touch|keys|fold --out DIR
			(--seconds S | --step NAME:S:TEXT ...) [--marker FILE]
		Records input for S seconds. With steps it shows TEXT and a
		countdown on the screen for each, and writes when it began to
		steps.txt, the kernel log and FILE (a trace_marker). touch: every hidraw node of a
		digitizer (touchpad, touch screen) as raw reports, and every
		evdev pointer (touchpad, TrackPoint, mouse, touch screen) as
		events. keys: evdev devices with brightness, volume or switch
		keys; a frame holding any other key is dropped, so no typing is
		recorded. fold: every input device, and the reports of digitizers
		and of the sensor hub; keys that type something are written as
		key 0, but for A. Twice a second samples.txt gets the lid, the
		switches, the sensors and what hp-wmi says.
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
import fcntl
import glob
import os
import select
import struct
import sys
import threading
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


# The keys that type something; A (30) is the one the fold step asks for.
TYPING = (set(range(2, 14)) | set(range(16, 28)) | set(range(31, 42))
	| set(range(43, 54)) | set(range(71, 84)) | {55, 57, 86, 89, 98, 117, 121,
	124})


def hidraw_is_sensor(node):
	"""True for a sensor hub: Usage Page Sensor (0x20) at its start."""
	name = os.path.basename(node)
	try:
		with open("/sys/class/hidraw/%s/device/report_descriptor" % name,
				"rb") as f:
			return f.read(2) == b"\x05\x20"
	except OSError:
		return False


def without_typing(frame):
	"""A frame of events that no longer says which letter was pressed."""
	if not any(e[1] == EV_KEY and e[2] in TYPING for e in frame):
		return frame
	return [(t, typ, 0 if typ == EV_KEY and code in TYPING else code,
			0 if typ == EV_MSC else val) for t, typ, code, val in frame]


def input_nodes(mode):
	"""[(node, kind, name, has switches)] of the devices to record."""
	nodes = []
	if mode != "keys":
		for node in sorted(glob.glob("/dev/hidraw*")):
			if hidraw_is_digitizer(node) \
					or (mode == "fold" and hidraw_is_sensor(node)):
				nodes.append((node, "hidraw", hidraw_name(node), False))
	for node in sorted(glob.glob("/dev/input/event*")):
		base = "/sys/class/input/%s/device" % os.path.basename(node)
		absb, relb, keyb, swb = (bits(base + "/capabilities/" + c)
			for c in ("abs", "rel", "key", "sw"))
		if mode == "touch":
			want = has(absb, 0x35) or has(relb, 0) or has(absb, 0)
			want = want and not has(keyb, 30)	# not a keyboard (KEY_A)
		elif mode == "keys":
			want = any(has(keyb, k) for k in (113, 114, 115, 224, 225, 248)) \
				or swb != 0
		else:
			want = True
		if want:
			nodes.append((node, "evdev", sysfs_name(base + "/name"),
				swb != 0))
	return nodes


class Recorder:
	def __init__(self, mode, out):
		self.mode = mode
		self.dropped = 0
		self.fds = {}	# fd: [kind, name, out file, frame, has switches]
		self.start = time.monotonic()
		os.makedirs(out, exist_ok=True)
		self.index = open(os.path.join(out, "devices.txt"), "w")
		for i, (node, kind, name, switches) in enumerate(input_nodes(mode)):
			try:
				fd = os.open(node, os.O_RDONLY | os.O_NONBLOCK)
			except OSError as e:
				self.index.write("%s %s %s: %s\n" % (node, kind, name, e))
				continue
			fn = "%d-%s-%s.txt" % (i, kind, os.path.basename(node))
			f = open(os.path.join(out, fn), "w")
			f.write("# %s %s %s\n" % (node, kind, name))
			self.index.write("%s %s %s -> %s\n" % (node, kind, name, fn))
			self.fds[fd] = [kind, name, f, [], switches]
			print("recording %s (%s)" % (name, kind))
		self.count = len(self.fds)

	def now(self):
		return time.monotonic() - self.start

	def _read(self, fd):
		kind, _name, out, frame, _switches = self.fds[fd]
		try:
			data = os.read(fd, 4096)
		except BlockingIOError:
			return
		except OSError:
			self._close(fd)
			return
		if not data:
			self._close(fd)
			return
		t = self.now()
		if kind == "hidraw":
			out.write("%.6f %s\n" % (t, data.hex()))
			return
		for off in range(0, len(data) - EVENT.size + 1, EVENT.size):
			_s, _us, typ, code, val = EVENT.unpack_from(data, off)
			frame.append((t, typ, code, val))
			if typ != EV_SYN or code != 0:
				continue
			done = frame[:]
			frame.clear()
			if self.mode == "keys" and any(e[1] == EV_KEY
					and e[2] not in KEY_WANTED for e in done):
				self.dropped += 1
				continue
			if self.mode == "fold":
				done = without_typing(done)
			for event in done:
				out.write("%.6f %d %d %d\n" % event)

	def run(self, end):
		"""Records until end (time of now())."""
		while True:
			left = end - self.now()
			if left <= 0:
				return
			if not self.fds:
				time.sleep(left)
				return
			ready, _, _ = select.select(list(self.fds), [], [], left)
			for fd in ready:
				self._read(fd)

	def switches(self):
		"""The state of every switch, also one that sent nothing."""
		out = []
		for fd, (_kind, name, _out, _frame, switches) in list(self.fds.items()):
			if not switches:
				continue
			state = bytearray(8)
			try:
				# EVIOCGSW(8)
				fcntl.ioctl(fd, 0x80000000 | 8 << 16 | ord("E") << 8 | 0x1b,
					state)
			except OSError:
				continue
			out.append("%s=0x%x" % (name.replace(" ", "_"),
				int.from_bytes(state, "little")))
		return out

	def _close(self, fd):
		self.fds.pop(fd)[2].close()
		os.close(fd)

	def close(self):
		for fd in list(self.fds):
			self._close(fd)
		if self.dropped:
			self.index.write("frames with other keys dropped: %d\n"
				% self.dropped)
		self.index.close()


def sample(recorder):
	"""One line with everything that may know the position."""
	words = ["%.3f" % recorder.now()]
	for path in glob.glob("/proc/acpi/button/lid/*/state"):
		words.append("lid=" + sysfs_name(path).split()[-1])
	words += recorder.switches()
	for name in ("tablet", "dock", "als"):
		path = "/sys/devices/platform/hp-wmi/" + name
		if os.path.exists(path):
			words.append("hp_%s=%s" % (name, sysfs_name(path)))
	for d in sorted(glob.glob("/sys/bus/iio/devices/iio:device*")):
		for path in sorted(glob.glob(d + "/in_*_raw")):
			words.append("%s/%s=%s" % (sysfs_name(d + "/name"),
				os.path.basename(path)[3:-4], sysfs_name(path)))
	return " ".join(words)


def sample_until(recorder, path, stop):
	"""A thread of its own: a sensor may take seconds to answer."""
	with open(path, "w") as f:
		while not stop.is_set():
			f.write(sample(recorder) + "\n")
			stop.wait(0.5)


def write_to(path, text):
	try:
		with open(path, "w") as f:
			f.write(text)
	except OSError:
		pass


def cmd_record(args):
	steps = []
	for step in args.step or []:
		name, seconds, text = step.split(":", 2)
		steps.append((name, float(seconds), text))
	recorder = Recorder(args.mode, args.out)
	total = sum(s[1] for s in steps)
	end = recorder.now()
	log = open(os.path.join(args.out, "steps.txt"), "w") if steps else None
	stop = threading.Event()
	sampler = None
	if args.mode == "fold":
		sampler = threading.Thread(target=sample_until, args=(recorder,
			os.path.join(args.out, "samples.txt"), stop))
		sampler.start()
	if not steps:
		recorder.run(args.seconds)
	for number, (name, seconds, text) in enumerate(steps):
		log.write("%.3f %s\n" % (recorder.now(), name))
		log.flush()
		for path in ("/dev/kmsg", args.marker):
			if path:
				write_to(path, "R5MARK step %s\n" % name)
		print("== step %s" % name)
		following = steps[number + 1][2] if number + 1 < len(steps) else "ready"
		write_to("/dev/tty", "\a\n\n>>> %d of %d: %s\n    (then: %s)\n"
			% (number + 1, len(steps), text, following))
		end += seconds
		while recorder.now() < end:
			write_to("/dev/tty", "\r    %3d s  (all steps: %3d s) "
				% (round(end - recorder.now()), round(total)))
			before = recorder.now()
			recorder.run(min(end, before + 0.5))
			total -= recorder.now() - before
	if steps:
		write_to("/dev/tty", "\a\n")
	seconds = recorder.now()
	stop.set()
	if sampler:
		sampler.join()
	recorder.close()
	if log:
		log.close()
	print("recorded %.0f s from %d devices" % (seconds, recorder.count))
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
	r.add_argument("--mode", choices=("touch", "keys", "fold"), required=True)
	r.add_argument("--seconds", type=float, default=25)
	r.add_argument("--out", required=True)
	r.add_argument("--step", action="append")
	r.add_argument("--marker")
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
