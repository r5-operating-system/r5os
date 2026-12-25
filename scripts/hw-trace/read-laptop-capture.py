#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Turns a laptop capture (capture-laptop.sh) into the reference for the
R5 diff, one file per air/OS group (docs/design/AIROS-HW-CAPTURE.md).

	read-laptop-capture.py <out-laptop-amd-1> [<reference dir>]

Writes <reference dir> (default <capture>/reference/):
	index.md          machine, what ran, what is missing
	g5-sleep.md       sleep states, FADT, each sleep: wake source, GPEs,
	                  LPS0/PMC, device order, xHCI commands, CPU state after
	g6-intel.md       ACPI devices, brightness and volume keys with the
	                  ACPI/EC/WMI events behind them, LPSS and GPIO, chassis
	g7-touch.md       per touch device: i2c-hid descriptor, the probe
	                  sequence decoded, the report layout, what a finger,
	                  two fingers and a palm send; PS/2 probe bytes
	g8-audio.md       codec IDs, pin defaults (firmware and Linux's
	                  changes), every verb at probe, playback, power save
	g10-bt.md         controller, init order, each LE link, MTU, pairing,
	                  load, suspend and reconnect
	xhci-sequence.txt every xHCI register access around a sleep, named
	device-pm.tsv     every device suspend and resume callback, in order
Only standard Python; reads the capture, writes nothing else.
"""

import collections
import os
import re
import struct
import sys

# --- common ----------------------------------------------------------------


def rd(path, binary=False):
	try:
		with open(path, "rb" if binary else "r",
				**({} if binary else {"errors": "replace"})) as f:
			return f.read()
	except OSError:
		return b"" if binary else ""


def kv_lines(text, sep=":"):
	out = {}
	for line in text.splitlines():
		if sep in line:
			k, v = line.split(sep, 1)
			out[k.strip()] = v.strip()
	return out


def parse_kmsg(text):
	"""[(seconds, message)] from a /dev/kmsg copy."""
	out = []
	for line in text.splitlines():
		if not line or line[0] == " ":
			continue
		head, _, msg = line.partition(";")
		parts = head.split(",")
		if len(parts) >= 3 and parts[2].isdigit():
			out.append((int(parts[2]) / 1e6, msg))
	return out


def kmsg_between(kmsg, start, end=None):
	"""Messages after the first marker containing start, up to the next
	marker (or the marker containing end)."""
	out = []
	on = False
	for t, msg in kmsg:
		if msg.startswith("R5MARK "):
			if on and (end is None or end in msg):
				break
			if start in msg:
				on = True
			continue
		if on:
			out.append((t, msg))
	return out


TRACE = re.compile(r"\[(\d+)\]\s+(?:\S{4,5}\s+)?(\d+\.\d+):\s+([\w:]+?):\s?(.*)$")


def parse_trace(text):
	"""[(seconds, event, details)]; trace markers as event 'MARK'."""
	out = []
	for line in text.splitlines():
		if line.startswith("#"):
			continue
		m = TRACE.search(line)
		if not m:
			continue
		t, ev, det = float(m.group(2)), m.group(3), m.group(4)
		if ev == "tracing_mark_write":
			ev = "MARK"
			det = det.replace("R5MARK ", "").strip()
		out.append((t, ev, det))
	return out


def phases(events):
	"""Split trace events at markers: [(marker, [events])]."""
	cur = ("(start)", [])
	out = [cur]
	for e in events:
		if e[1] == "MARK":
			cur = (e[2], [])
			out.append(cur)
		else:
			cur[1].append(e)
	return [p for p in out if p[1] or p[0] != "(start)"]


class Doc:
	def __init__(self, title):
		self.lines = ["# " + title, ""]

	def h(self, text, level=2):
		self.lines += ["#" * level + " " + text, ""]

	def p(self, text=""):
		self.lines.append(text)

	def table(self, head, rows):
		if not rows:
			self.p("(none)")
			self.p()
			return
		self.p("| " + " | ".join(head) + " |")
		self.p("|" + "---|" * len(head))
		for r in rows:
			self.p("| " + " | ".join(str(c).replace("|", "/") for c in r) + " |")
		self.p()

	def code(self, lines, limit=200):
		lines = list(lines)
		self.p("```")
		self.lines += lines[:limit]
		if len(lines) > limit:
			self.p("... %d more lines" % (len(lines) - limit))
		self.p("```")
		self.p()

	def write(self, path):
		with open(path, "w", encoding="utf-8") as f:
			f.write("\n".join(self.lines) + "\n")


# --- group 5: sleep --------------------------------------------------------

FADT_FLAGS = ["WBINVD", "WBINVD_FLUSH", "PROC_C1", "P_LVL2_UP", "PWR_BUTTON",
	"SLP_BUTTON", "FIX_RTC", "RTC_S4", "TMR_VAL_EXT", "DCK_CAP", "RESET_REG_SUP",
	"SEALED_CASE", "HEADLESS", "CPU_SW_SLP", "PCI_EXP_WAK", "USE_PLATFORM_CLOCK",
	"S4_RTC_STS_VALID", "REMOTE_POWER_ON_CAPABLE", "FORCE_APIC_CLUSTER_MODEL",
	"FORCE_APIC_PHYSICAL_DESTINATION_MODE", "HW_REDUCED_ACPI",
	"LOW_POWER_S0_IDLE_CAPABLE"]


def decode_fadt(data):
	if len(data) < 116:
		return []
	rows = [("revision", data[8]), ("preferred PM profile", data[45]),
		("SCI_INT", struct.unpack_from("<H", data, 46)[0]),
		("PM1a_EVT_BLK", "0x%x" % struct.unpack_from("<I", data, 56)[0]),
		("PM1a_CNT_BLK", "0x%x" % struct.unpack_from("<I", data, 64)[0]),
		("GPE0_BLK", "0x%x" % struct.unpack_from("<I", data, 80)[0]),
		("GPE0_BLK_LEN", data[92])]
	flags = struct.unpack_from("<I", data, 112)[0]
	rows.append(("Flags", "0x%08x: %s" % (flags, ", ".join(
		n for i, n in enumerate(FADT_FLAGS) if flags >> i & 1))))
	return rows


def gpe_counts(text):
	out = {}
	for line in text.splitlines():
		m = re.match(r"(\S+?):\s+(\d+)", line)
		if m:
			out[m.group(1)] = int(m.group(2))
	return out


def wakeup_sources(text):
	out = {}
	lines = text.splitlines()
	for line in lines[1:]:
		f = line.split()
		if len(f) >= 4 and f[1].isdigit():
			out[f[0]] = (int(f[1]), int(f[2]), int(f[3]))
	return out


def diff_lines(a, b):
	al, bl = set(a.splitlines()), set(b.splitlines())
	return ["- " + x for x in a.splitlines() if x not in bl] + \
		["+ " + x for x in b.splitlines() if x not in al]


KMSG_SLEEP = re.compile(r"PM:|ACPI|LPS0|s2idle|amd_pmc|pmc_core|intel_pmc|"
	r"wakeup|Wakeup|xhci|usb \d|EC:|_DSM|GPE|resume|suspend", re.I)
SUBSYS = re.compile(r"xhci|usb|i2c|hid|snd|hda|nvme|iwl|mt7|rtw|ath|btusb|"
	r"amdgpu|i915|thunderbolt|ucsi|pmc|acpi", re.I)


def group5(cap, ref, kmsg):
	d = Doc("Group 5: sleep, wake and power (Linux reference)")
	d.p("Source: %s. Compare R5's `arch_s2idle.cpp`, `arch_suspend.cpp`, the "
		"ACPI bus manager, xHCI, i2c_hid and amd_pstates/intel_pstates "
		"against each table." % os.path.basename(cap))
	d.p()
	d.h("States offered")
	d.code(rd(os.path.join(cap, "sleep/power-states.txt")).splitlines())
	d.h("FADT")
	d.table(("field", "value"), decode_fadt(rd(os.path.join(cap, "acpi/FACP.dat"),
		True)))
	d.h("Sleep objects in DSDT/SSDT")
	rows = []
	for fn in sorted(os.listdir(os.path.join(cap, "acpi")) if os.path.isdir(
			os.path.join(cap, "acpi")) else []):
		data = rd(os.path.join(cap, "acpi", fn), True)
		names = [n for n in ("_S0_", "_S3_", "_S4_", "_S5_", "_PTS", "_WAK",
			"_TTS", "_LID", "_PRW") if n.encode() in data]
		if names:
			rows.append((fn, " ".join(names)))
	d.table(("table", "names found"), rows)
	d.p("LPIT present: %s" % os.path.exists(os.path.join(cap, "acpi/LPIT.dat")))
	d.p()
	d.h("Boot messages about sleep")
	d.code(m for _t, m in kmsg if re.search(
		r"LPS0|S0 idle|supports S|PM: |amd_pmc|pmc_core|amd-pstate|intel_pstate",
		m) and not m.startswith("PM: calling") and "returned" not in m)
	wifi = rd(os.path.join(cap, "sleep/wifi.txt"))
	if wifi:
		d.h("Wi-Fi before and after")
		d.code(wifi.splitlines())
	pm_rows = []
	sdir = os.path.join(cap, "sleep")
	for name in sorted(os.listdir(sdir)) if os.path.isdir(sdir) else []:
		c = os.path.join(sdir, name)
		if not os.path.exists(os.path.join(c, "result.txt")):
			continue
		d.h("Sleep %s" % name)
		d.code(rd(os.path.join(c, "result.txt")).splitlines())
		b, a = (lambda f: rd(os.path.join(c, "before", f)),
			lambda f: rd(os.path.join(c, "after", f)))
		gb, ga = gpe_counts(b("gpe.txt")), gpe_counts(a("gpe.txt"))
		d.h("GPE and SCI counts that changed", 3)
		d.table(("source", "before", "after", "+"), [(k, gb.get(k, 0), v,
			v - gb.get(k, 0)) for k, v in sorted(ga.items()) if v != gb.get(k, 0)])
		wb, wa = wakeup_sources(b("wakeup_sources.txt")), \
			wakeup_sources(a("wakeup_sources.txt"))
		d.h("Wakeup sources that fired", 3)
		d.table(("source", "+active", "+events", "+wakeups"), [(k,
			v[0] - wb.get(k, (0, 0, 0))[0], v[1] - wb.get(k, (0, 0, 0))[1],
			v[2] - wb.get(k, (0, 0, 0))[2]) for k, v in sorted(wa.items())
			if v != wb.get(k, (0, 0, 0))])
		for f, title in (("suspend_stats.txt", "suspend_stats"),
				("residency.txt", "low-power residency"),
				("pmc.txt", "PMC (s0ix / SLP_S0)"), ("msr.txt", "CPU MSRs"),
				("cpufreq.txt", "cpufreq"), ("lsusb-tree.txt", "USB tree"),
				("net.txt", "network devices"), ("input.txt", "input devices"),
				("bt.txt", "Bluetooth links"), ("gpu.txt", "GPU power")):
			dl = diff_lines(b(f), a(f))
			d.h("%s: before -> after" % title, 3)
			d.code(dl if dl else ["(unchanged)"], 80)
		d.h("PMC after", 3)
		d.code(a("pmc.txt").splitlines(), 60)
		ks = kmsg_between(kmsg, "sleep %s start" % name)
		d.h("Kernel messages", 3)
		d.code(("%10.6f %s" % (t, m) for t, m in ks
			if KMSG_SLEEP.search(m) and "calling" not in m), 250)
		slow = []
		for t, m in ks:
			mm = re.search(r"call (\S+)\+? returned (-?\d+) after (\d+) usecs", m)
			if mm:
				slow.append((int(mm.group(3)), mm.group(1), mm.group(2)))
		d.h("Slowest device callbacks (pm_print_times)", 3)
		d.table(("usecs", "device", "ret"), [(u, n, r) for u, n, r in
			sorted(slow, reverse=True)[:20]])
		ev = parse_trace(rd(os.path.join(c, "events.txt")))
		sr = [(t, det) for t, e, det in ev if e == "suspend_resume"]
		d.h("Suspend and resume steps (power:suspend_resume)", 3)
		d.code("%10.6f %s" % x for x in sr)
		for t, e, det in ev:
			if e in ("device_pm_callback_start", "device_pm_callback_end"):
				pm_rows.append((name, "%.6f" % t, e.rsplit("_", 1)[1], det))
		sel = [(t, det) for t, e, det in ev if e == "device_pm_callback_start"
			and SUBSYS.search(det)]
		d.h("Device callbacks of USB, I2C, HID, sound, storage, network, GPU, "
			"ACPI (in order)", 3)
		d.code("%10.6f %s" % x for x in sel)
		xe = collections.Counter(e for _t, e, _d in ev if e.startswith("xhci"))
		d.h("xHCI events", 3)
		d.table(("event", "count"), sorted(xe.items()))
		d.code(("%10.6f %s %s" % (t, e, det) for t, e, det in ev
			if e in ("xhci_handle_command", "xhci_handle_port_status",
				"xhci_setup_device_slot", "xhci_stop_device",
				"xhci_hub_status_data")), 150)
		i2c = [(t, e, det) for t, e, det in ev if e.startswith("i2c_")]
		if i2c:
			d.h("Touch device I2C traffic at resume", 3)
			d.code(("%10.6f %s %s" % x for x in i2c), 60)
		hda = [(t, e, det) for t, e, det in ev if e.startswith("hda_")]
		if hda:
			d.h("HDA verbs at suspend and resume", 3)
			d.code(("%10.6f %s" % (t, decode_verb_line(det)) for t, e, det in hda
				if e == "hda_send_cmd"), 120)
	with open(os.path.join(ref, "device-pm.tsv"), "w") as f:
		f.write("sleep\ttime\tstart/end\tdevice\n")
		for r in pm_rows:
			f.write("\t".join(r) + "\n")
	d.p("Every device callback, in order: `device-pm.tsv`.")
	d.write(os.path.join(ref, "g5-sleep.md"))


# --- group 6: Intel laptops, keys, ACPI devices ----------------------------

ACPI_IDS = {"INT33D5": "Intel HID event (intel_hid)", "INT33D6": "Intel virtual "
	"buttons", "LNXVIDEO": "ACPI video bus", "PNP0C0D": "lid", "PNP0C0C":
	"power button", "PNP0C0E": "sleep button", "PNP0C09": "embedded controller",
	"ACPI0003": "AC adapter", "PNP0C0A": "battery", "PNP0C50": "I2C HID",
	"ACPI0010": "processor container", "AMDI0010": "AMD I2C", "AMDI0030":
	"AMD GPIO", "AMDI0005": "AMD PMC", "AMDI0006": "AMD PMC", "AMDI0007":
	"AMD PMC", "AMDI0008": "AMD PMC", "AMDI0009": "AMD PMC", "AMDI0011": "AMD SFH",
	"INT33C2": "LPSS I2C", "INT3432": "LPSS I2C", "INT3433": "LPSS I2C",
	"INT34BB": "Comet Lake GPIO", "INT34C5": "Tiger Lake GPIO",
	"INT34C6": "Tiger Lake-H GPIO", "INT3450": "Cannon Lake-H GPIO",
	"INT345D": "Ice Lake GPIO", "INTC1055": "Tiger Lake-LP GPIO",
	"INT33A1": "Intel low-power S0 (LPS0)", "PNP0D80": "Windows low-power S0 "
	"(LPS0)", "PNP0C14": "WMI", "LEN0268": "ThinkPad ACPI", "LEN0071": "Lenovo "
	"keyboard", "HPQ6001": "HP wireless button", "HPQ6007": "HP WMI",
	"INTC1092": "Intel thermal", "MSFT0101": "TPM"}
KEY_NAMES = {113: "MUTE", 114: "VOLUMEDOWN", 115: "VOLUMEUP", 224:
	"BRIGHTNESSDOWN", 225: "BRIGHTNESSUP", 227: "SWITCHVIDEOMODE", 243:
	"BRIGHTNESS_CYCLE", 244: "BRIGHTNESS_AUTO", 248: "MICMUTE", 431:
	"DISPLAYTOGGLE", 0x1d0: "FN", 0x2f0: "BRIGHTNESS_MIN", 0x2f1:
	"BRIGHTNESS_MAX", 0x247: "ROTATE_LOCK_TOGGLE"}
SW_NAMES = {0: "SW_LID", 1: "SW_TABLET_MODE", 2: "SW_HEADPHONE_INSERT",
	4: "SW_MICROPHONE_INSERT", 0xc: "SW_DOCK"}


def read_session(path):
	"""devices.txt and the recorded files of a laptop-tools.py session."""
	out = []
	idx = rd(os.path.join(path, "devices.txt"))
	for line in idx.splitlines():
		m = re.match(r"(\S+) (hidraw|evdev) (.*) -> (\S+)$", line)
		if m:
			out.append((m.group(1), m.group(2), m.group(3),
				rd(os.path.join(path, m.group(4))).splitlines()[1:]))
	return out


def group6(cap, ref, kmsg):
	d = Doc("Group 6: Intel laptops, keys and ACPI devices (Linux reference)")
	machine = rd(os.path.join(cap, "inventory/machine.txt"))
	d.p("Compare R5's intel_hid, acpi_video, i2c_hid GPIO interrupts, "
		"pch_i2c and smbios (chassis type) against these tables.")
	d.p()
	mk = kv_lines(machine)
	d.table(("field", "value"), [(k, mk.get(k, "")) for k in ("machine",
		"chassis_type", "bios_version", "bios_date", "cpus")])
	d.h("ACPI devices that matter")
	rows = []
	for line in rd(os.path.join(cap, "inventory/acpi-devices.txt")).splitlines():
		m = re.match(r"(\S+) hid=(\S*) path=(\S*) status=(\S*) node=(\S*)", line)
		if not m:
			continue
		hid = m.group(2) or m.group(1).split(":")[0]
		if hid in ACPI_IDS:
			rows.append((hid, ACPI_IDS[hid], m.group(3), m.group(4), m.group(5)))
	d.table(("HID", "what", "path", "_STA", "Linux device"), rows)
	d.h("Backlight")
	d.code(rd(os.path.join(cap, "inventory/backlight.txt")).splitlines()
		+ ["after the keys:"]
		+ rd(os.path.join(cap, "keys/backlight-after.txt")).splitlines())
	d.h("Key presses: which device sent what")
	rows = []
	for node, _kind, name, lines in read_session(os.path.join(cap,
			"keys/session")):
		for line in lines:
			f = line.split()
			if len(f) != 4:
				continue
			t, typ, code, val = float(f[0]), int(f[1]), int(f[2]), int(f[3])
			if typ == 1:
				rows.append(("%.3f" % t, name, KEY_NAMES.get(code, code),
					{0: "up", 1: "down", 2: "repeat"}.get(val, val)))
			elif typ == 5:
				rows.append(("%.3f" % t, name, SW_NAMES.get(code, code), val))
			elif typ == 4 and code == 4:
				rows.append(("%.3f" % t, name, "scancode", "0x%x" % val))
	d.table(("s", "device", "key", "value"), rows)
	d.h("ACPI, EC and WMI messages while the keys were pressed")
	d.code(("%10.6f %s" % (t, m) for t, m in kmsg_between(kmsg, "keys session")
		if re.search(r"EC|Query|_Q|Notify|notify|video|wmi|WMI|hotkey|"
			r"intel-hid|intel_hid|thinkpad|hp_wmi|button|GPE", m)), 250)
	gb = gpe_counts(rd(os.path.join(cap, "keys/before/gpe.txt")))
	ga = gpe_counts(rd(os.path.join(cap, "keys/after/gpe.txt")))
	d.h("GPE counts during the keys")
	d.table(("source", "+"), [(k, v - gb.get(k, 0)) for k, v in sorted(ga.items())
		if v != gb.get(k, 0)])
	d.h("I2C and GPIO controllers (LPSS / AMD)")
	d.code(line for line in rd(os.path.join(cap,
		"inventory/pci-power.txt")).splitlines()
		if re.search(r"class=0x(0c80|1180|0c05)|i2c|lpss|smbus", line, re.I))
	d.code(line for line in rd(os.path.join(cap,
		"inventory/i2c-devices.txt")).splitlines() if "hid=" in line)
	d.h("Interrupt lines of I2C HID devices")
	names = [l.split()[0] for l in rd(os.path.join(cap,
		"touch/devices.txt")).splitlines() if l and not l.startswith("smbus")]
	d.code(line for line in rd(os.path.join(cap,
		"inventory/interrupts.txt")).splitlines()
		if any(n in line for n in names) or re.search(r"gpio|pinctrl", line, re.I))
	d.p("Pin configuration: `inventory/pinctrl/` and `inventory/gpio.txt`.")
	d.p()
	pmc = rd(os.path.join(cap, "sleep/boot/pmc.txt"))
	if "pmc_core" in pmc:
		d.h("Intel PMC at boot (power gating, LTR, package C-states)")
		d.code(pmc.splitlines(), 200)
	gpu = rd(os.path.join(cap, "sleep/boot/gpu.txt"))
	if "i915" in gpu:
		d.h("i915 power state at boot (DMC, runtime PM, PSR, power wells)")
		d.code(gpu.splitlines(), 200)
	d.write(os.path.join(ref, "g6-intel.md"))


# --- group 7: touch --------------------------------------------------------

USAGES = {
	(0x01, 0x01): "Pointer", (0x01, 0x02): "Mouse", (0x01, 0x30): "X",
	(0x01, 0x31): "Y", (0x01, 0x38): "Wheel", (0x0c, 0x238): "AC Pan",
	(0x0d, 0x04): "Touch Screen", (0x0d, 0x05): "Touch Pad",
	(0x0d, 0x0e): "Device Configuration", (0x0d, 0x22): "Finger",
	(0x0d, 0x23): "Device Settings", (0x0d, 0x30): "Tip Pressure",
	(0x0d, 0x42): "Tip Switch", (0x0d, 0x47): "Confidence",
	(0x0d, 0x48): "Width", (0x0d, 0x49): "Height", (0x0d, 0x51): "Contact ID",
	(0x0d, 0x52): "Input Mode", (0x0d, 0x53): "Device Index",
	(0x0d, 0x54): "Contact Count", (0x0d, 0x55): "Contact Count Maximum",
	(0x0d, 0x56): "Scan Time", (0x0d, 0x57): "Surface Switch",
	(0x0d, 0x58): "Button Switch", (0x0d, 0x59): "Pad Type",
	(0x0d, 0x60): "Latency Mode", (0xff00, 0xc5): "Certification Blob",
}


def usage_name(page, usage):
	if page == 0x09:
		return "Button %d" % usage
	return USAGES.get((page, usage), "0x%x:0x%x" % (page, usage))


def parse_rdesc(data):
	"""{(kind, report id): [field]} with field = dict(name, bit, size, count
	index, const, signed)."""
	reports = collections.defaultdict(list)
	offsets = collections.Counter()
	g = {"page": 0, "lmin": 0, "lmax": 0, "size": 0, "count": 0, "id": 0}
	stack = []
	usages = []
	umin = umax = None
	colls = []
	i = 0
	while i < len(data):
		b = data[i]
		if b == 0xfe:
			i += 3 + data[i + 1]
			continue
		n = (0, 1, 2, 4)[b & 3]
		typ, tag = (b >> 2) & 3, b >> 4
		raw = data[i + 1:i + 1 + n]
		val = int.from_bytes(raw, "little") if n else 0
		sval = int.from_bytes(raw, "little", signed=True) if n else 0
		i += 1 + n
		if typ == 1:
			if tag == 0:
				g["page"] = val
			elif tag == 1:
				g["lmin"] = sval
			elif tag == 2:
				g["lmax"] = sval if g["lmin"] < 0 else val
			elif tag == 7:
				g["size"] = val
			elif tag == 8:
				g["id"] = val
			elif tag == 9:
				g["count"] = val
			elif tag == 10:
				stack.append(dict(g))
			elif tag == 11 and stack:
				g = stack.pop()
		elif typ == 2:
			full = val if n == 4 else (g["page"] << 16) | val
			if tag == 0:
				usages.append(full)
			elif tag == 1:
				umin = full
			elif tag == 2:
				umax = full
		elif typ == 0:
			if tag == 10:
				colls.append(usages[0] if usages else 0)
			elif tag == 12 and colls:
				colls.pop()
			elif tag in (8, 9, 11):
				kind = {8: "input", 9: "output", 11: "feature"}[tag]
				key = (kind, g["id"])
				ulist = list(usages)
				if not ulist and umin is not None and umax is not None:
					ulist = list(range(umin, umax + 1))
				const = bool(val & 1)
				for k in range(g["count"]):
					u = ulist[min(k, len(ulist) - 1)] if ulist else 0
					reports[key].append({
						"name": "padding" if const or not ulist else
							usage_name(u >> 16, u & 0xffff),
						"bit": offsets[key], "size": g["size"], "const": const,
						"signed": g["lmin"] < 0, "lmin": g["lmin"], "lmax": g["lmax"],
						"array": not (val & 2),
						"coll": usage_name(colls[-1] >> 16, colls[-1] & 0xffff)
							if colls else ""})
					offsets[key] += g["size"]
			usages = []
			umin = umax = None
		if typ == 0 and tag == 10:
			usages = []
			umin = umax = None
	return reports


def field_value(payload, f):
	bit, size = f["bit"], f["size"]
	if size == 0 or (bit + size + 7) // 8 > len(payload):
		return None
	v = int.from_bytes(payload, "little") >> bit & ((1 << size) - 1)
	if f["signed"] and v >> (size - 1):
		v -= 1 << size
	return v


HID_CMDS = {1: "RESET", 2: "GET_REPORT", 3: "SET_REPORT", 4: "GET_IDLE",
	5: "SET_IDLE", 6: "GET_PROTOCOL", 7: "SET_PROTOCOL", 8: "SET_POWER"}
I2C_EV = re.compile(r"i2c-(\d+) #(\d+) a=([0-9a-f]+) f=([0-9a-f]+) l=(\d+)"
	r"(?: \[([0-9a-f-]*)\])?")


def decode_i2c(events):
	"""Per address: the i2c-hid conversation decoded."""
	by_addr = collections.defaultdict(list)
	for t, e, det in events:
		m = I2C_EV.search(det)
		if not m or e not in ("i2c_write", "i2c_reply"):
			continue
		data = bytes.fromhex(m.group(6).replace("-", "")) if m.group(6) else b""
		by_addr[(m.group(1), m.group(3))].append((t, e, data))
	out = {}
	for key, evs in by_addr.items():
		lines = []
		desc = None
		regs = {}
		last_write = b""
		for t, e, data in evs:
			if e == "i2c_write":
				last_write = data
				reg = int.from_bytes(data[:2], "little") if len(data) >= 2 else None
				if desc and reg == regs.get("command") and len(data) >= 4:
					op = data[3] & 0x0f
					rid = data[2] & 0x0f
					rtype = (data[2] >> 4) & 3
					what = HID_CMDS.get(op, "op %d" % op)
					if op == 8:
						what += " %s" % ("ON" if data[2] & 3 == 0 else "SLEEP")
					elif op in (2, 3):
						what += " %s id %d" % ({1: "input", 2: "output",
							3: "feature"}.get(rtype, rtype), rid if rid != 15
							else data[4])
					lines.append("%10.6f write cmd  %s  [%s]" % (t, what,
						data.hex(" ")))
				else:
					name = {v: k for k, v in regs.items()}.get(reg, "reg 0x%04x"
						% reg if reg is not None else "?")
					lines.append("%10.6f write %s [%s]" % (t, name, data.hex(" ")))
			else:
				if desc is None and len(data) == 30 and data[0] == 30:
					f = struct.unpack_from("<HHHHHHHHHHHHH", data, 0)
					desc = dict(zip(("wHIDDescLength", "bcdVersion",
						"wReportDescLength", "wReportDescRegister",
						"wInputRegister", "wMaxInputLength", "wOutputRegister",
						"wMaxOutputLength", "wCommandRegister", "wDataRegister",
						"wVendorID", "wProductID", "wVersionID"), f))
					desc["descriptor register"] = int.from_bytes(last_write[:2],
						"little") if len(last_write) >= 2 else None
					regs = {"command": desc["wCommandRegister"],
						"data": desc["wDataRegister"],
						"input": desc["wInputRegister"],
						"report descriptor": desc["wReportDescRegister"],
						"output": desc["wOutputRegister"]}
					lines.append("%10.6f read HID descriptor (30 bytes)" % t)
				else:
					lines.append("%10.6f read %d bytes [%s]" % (t, len(data),
						data[:24].hex(" ") + (" ..." if len(data) > 24 else "")))
		out[key] = (desc, lines)
	return out


def summarise_reports(lines, rdesc):
	"""What a session's raw reports carried, per report id."""
	reports = parse_rdesc(rdesc)
	uses_ids = any(k[1] for k in reports)
	per_id = collections.Counter()
	stats = collections.defaultdict(lambda: [None, None, collections.Counter()])
	for line in lines:
		f = line.split()
		if len(f) != 2:
			continue
		data = bytes.fromhex(f[1])
		rid = data[0] if uses_ids else 0
		payload = data[1:] if uses_ids else data
		per_id[rid] += 1
		for fld in reports.get(("input", rid), []):
			if fld["const"]:
				continue
			v = field_value(payload, fld)
			if v is None:
				continue
			s = stats[(rid, fld["name"])]
			s[0] = v if s[0] is None else min(s[0], v)
			s[1] = v if s[1] is None else max(s[1], v)
			if fld["size"] <= 8:
				s[2][v] += 1
	rows = []
	for (rid, name), (lo, hi, hist) in sorted(stats.items()):
		common = ", ".join("%d:%d" % kv for kv in hist.most_common(6))
		rows.append((rid, name, lo, hi, common))
	return per_id, rows


def group7(cap, ref, kmsg):
	d = Doc("Group 7: touchpads, touch screen, TrackPoint (Linux reference)")
	d.p("Compare R5's i2c_hid (`HIDDevice.cpp`, `InputReadyLine.cpp`), "
		"hid_shared `TouchpadProtocolHandler.cpp` and the PS/2 drivers "
		"against each table.")
	d.p()
	d.h("Devices")
	d.code(rd(os.path.join(cap, "touch/devices.txt")).splitlines())
	tdir = os.path.join(cap, "touch")
	probe = parse_trace(rd(os.path.join(tdir, "probe-trace.txt")))
	conv = decode_i2c(probe)
	for (adapter, addr), (desc, lines) in sorted(conv.items()):
		d.h("I2C %s address 0x%s" % (adapter, addr))
		if desc:
			d.table(("HID descriptor field", "value"), [(k, "0x%04x" % v
				if isinstance(v, int) else v) for k, v in desc.items()])
		d.h("Probe conversation (Linux, in order)", 3)
		d.code(lines, 120)
	smb = [x for x in probe if x[1].startswith("smbus")]
	if smb:
		d.h("SMBus (RMI4 companion) at probe")
		d.code(("%10.6f %s %s" % x for x in smb), 120)
	# Report layouts and the session, per HID device with a digitizer.
	session = read_session(os.path.join(tdir, "session"))
	for fn in sorted(os.listdir(tdir)) if os.path.isdir(tdir) else []:
		if not fn.endswith(".rdesc"):
			continue
		rdesc = rd(os.path.join(tdir, fn), True)
		if b"\x05\x0d" not in rdesc:
			continue
		info = rd(os.path.join(tdir, fn[:-6] + ".txt"))
		name = kv_lines(info, "=").get("HID_NAME", fn)
		d.h("%s (%s)" % (name, fn[:-6]))
		d.p("Report descriptor: %d bytes." % len(rdesc))
		d.p()
		rows = []
		for (kind, rid), fields in sorted(parse_rdesc(rdesc).items()):
			grouped = []
			for f in fields:
				if grouped and grouped[-1][0] == f["name"] and \
						grouped[-1][2] == f["size"]:
					grouped[-1][3] += 1
				else:
					grouped.append([f["name"], f["bit"], f["size"], 1,
						f["coll"], "%d..%d" % (f["lmin"], f["lmax"])])
			for g in grouped:
				rows.append((kind, rid, g[0], g[1], g[2], g[3], g[4], g[5]))
		d.table(("kind", "id", "field", "bit", "size", "count", "collection",
			"logical"), rows)
		hidraw = [s for s in session if s[1] == "hidraw" and s[2] == name]
		for _node, _k, _n, lines in hidraw:
			per_id, stat = summarise_reports(lines, rdesc)
			d.h("Session: %d reports %s" % (sum(per_id.values()),
				dict(per_id)), 3)
			d.table(("id", "field", "min", "max", "most common value:count"),
				stat)
	for node, kind, name, lines in session:
		if kind != "evdev":
			continue
		c = collections.Counter()
		for line in lines:
			f = line.split()
			if len(f) == 4:
				c[(int(f[1]), int(f[2]))] += 1
		d.h("evdev %s (%s)" % (name, node))
		d.table(("type", "code", "events"), [(t, code, n) for (t, code), n in
			sorted(c.items())])
	ps2 = kmsg_between(kmsg, "touch ps2 rescan")
	if ps2:
		d.h("PS/2 pointer probe (i8042 bytes, psmouse, RMI4)")
		d.code(("%10.6f %s" % (t, m) for t, m in ps2 if re.search(
			r"i8042|psmouse|rmi|synaptics|elantech|alps|trackpoint", m, re.I)), 400)
	d.write(os.path.join(ref, "g7-touch.md"))


# --- group 8: audio --------------------------------------------------------

VERB12 = {0xf00: "GET_PARAMETER", 0xf01: "GET_CONNECT_SEL", 0x701:
	"SET_CONNECT_SEL", 0xf02: "GET_CONNECT_LIST", 0xf03: "GET_PROC_STATE",
	0x703: "SET_PROC_STATE", 0xf04: "GET_SDI_SELECT", 0x704: "SET_SDI_SELECT",
	0xf05: "GET_POWER_STATE", 0x705: "SET_POWER_STATE", 0xf06: "GET_CONV",
	0x706: "SET_CHANNEL_STREAMID", 0xf07: "GET_PIN_WIDGET_CONTROL", 0x707:
	"SET_PIN_WIDGET_CONTROL", 0xf08: "GET_UNSOLICITED_RESPONSE", 0x708:
	"SET_UNSOLICITED_ENABLE", 0xf09: "GET_PIN_SENSE", 0x709: "EXEC_PIN_SENSE",
	0xf0c: "GET_EAPD_BTLENABLE", 0x70c: "SET_EAPD_BTLENABLE", 0xf0d:
	"GET_DIGI_CONVERT_1", 0x70d: "SET_DIGI_CONVERT_1", 0x70e:
	"SET_DIGI_CONVERT_2", 0xf15: "GET_GPIO_DATA", 0x715: "SET_GPIO_DATA",
	0xf16: "GET_GPIO_MASK", 0x716: "SET_GPIO_MASK", 0xf17: "GET_GPIO_DIRECTION",
	0x717: "SET_GPIO_DIRECTION", 0xf1c: "GET_CONFIG_DEFAULT", 0x71c:
	"SET_CONFIG_DEFAULT_0", 0x71d: "SET_CONFIG_DEFAULT_1", 0x71e:
	"SET_CONFIG_DEFAULT_2", 0x71f: "SET_CONFIG_DEFAULT_3", 0xf20:
	"GET_SUBSYSTEM_ID", 0x7ff: "CODEC_RESET", 0xf2d: "GET_CVT_CHAN_COUNT",
	0x72d: "SET_CVT_CHAN_COUNT", 0x73e: "SET_DIGI_CONVERT_3"}
VERB4 = {2: "SET_CONVERTER_FORMAT", 3: "SET_AMP_GAIN_MUTE", 4: "SET_PROC_COEF",
	5: "SET_COEF_INDEX", 0xa: "GET_CONVERTER_FORMAT", 0xb: "GET_AMP_GAIN_MUTE",
	0xc: "GET_PROC_COEF", 0xd: "GET_COEF_INDEX"}


def decode_verb(v):
	cad, nid = v >> 28, (v >> 20) & 0xff
	v4 = (v >> 16) & 0xf
	if v4 in VERB4:
		return cad, nid, VERB4[v4], v & 0xffff
	verb = (v >> 8) & 0xfff
	return cad, nid, VERB12.get(verb, "verb 0x%03x" % verb), v & 0xff


def decode_verb_line(det):
	m = re.search(r"val=0x([0-9a-f]+)", det)
	if not m:
		return det
	cad, nid, name, pl = decode_verb(int(m.group(1), 16))
	return "codec %d nid 0x%02x %s 0x%x" % (cad, nid, name, pl)


PIN_DEV = ["Line Out", "Speaker", "HP Out", "CD", "SPDIF Out", "Digital Out",
	"Modem Line", "Modem Handset", "Line In", "Aux", "Mic In", "Telephony",
	"SPDIF In", "Digital In", "Reserved", "Other"]
PIN_CONN = ["Jack", "None", "Fixed", "Both"]


def decode_pin(v):
	return "%s, %s, location 0x%02x, connection %d, color %d, misc %d, " \
		"assoc %d, seq %d" % (PIN_CONN[v >> 30], PIN_DEV[(v >> 20) & 0xf],
		(v >> 24) & 0x3f, (v >> 16) & 0xf, (v >> 12) & 0xf, (v >> 8) & 0xf,
		(v >> 4) & 0xf, v & 0xf)


def pin_table(text, section):
	out = {}
	on = False
	for line in text.splitlines():
		if line.startswith("== "):
			on = line.endswith("/" + section)
			continue
		m = re.match(r"(0x[0-9a-f]+)\s+(0x[0-9a-f]+)", line)
		if on and m:
			out[int(m.group(1), 16)] = int(m.group(2), 16)
	return out


def group8(cap, ref, _kmsg):
	d = Doc("Group 8: audio, HDA codec (Linux reference)")
	adir = os.path.join(cap, "audio")
	if not os.path.isdir(adir):
		d.p("No audio capture on this machine (group 8 is captured on the "
			"Intel laptop; a CS35L41 amplifier is never captured).")
		d.write(os.path.join(ref, "g8-audio.md"))
		return
	d.p("Legacy HDA driver (snd_hda_intel, dsp_driver=1), the path R5's hda "
		"driver takes. Compare R5's `hda_codec.cpp` and `hda_multi_audio.cpp` "
		"(and air/OS's ALC287 setup) against each phase.")
	d.p()
	codec = rd(os.path.join(adir, "codec.txt"))
	d.code(line for line in codec.splitlines() if re.match(
		r"(== |Codec:|Address:|Vendor Id:|Subsystem Id:|Revision Id:|"
		r"AFG Function Id:|Default PCM:|Default Amp-In|Default Amp-Out|"
		r"GPIO:|Power:)", line))
	hw = rd(os.path.join(adir, "hwdep.txt"))
	init, drv = pin_table(hw, "init_pin_configs"), pin_table(hw, "driver_pin_configs")
	d.h("Pin defaults: firmware, and what Linux changes")
	d.table(("nid", "firmware", "decoded", "Linux sets"), [("0x%02x" % n,
		"0x%08x" % v, decode_pin(v), "0x%08x %s" % (drv[n], decode_pin(drv[n]))
		if n in drv else "") for n, v in sorted(init.items())])
	d.code(line for line in hw.splitlines() if "modelname" in line
		or "hints" in line or line.startswith(("model", "chip")))
	ev = parse_trace(rd(os.path.join(adir, "trace.txt")))
	for marker, evs in phases(ev):
		sends = [(t, decode_verb(int(re.search(r"val=0x([0-9a-f]+)", det).group(1),
			16))) for t, e, det in evs if e == "hda_send_cmd"
			and "val=0x" in det]
		if not sends:
			continue
		gets = sum(1 for _t, (_c, _n, name, _p) in sends if name.startswith("GET"))
		d.h("%s: %d verbs (%d reads)" % (marker, len(sends), gets))
		lines = []
		coef_idx = {}
		for t, (cad, nid, name, pl) in sends:
			if name == "SET_COEF_INDEX":
				coef_idx[(cad, nid)] = pl
				continue
			if name == "SET_PROC_COEF":
				lines.append("%10.6f codec %d nid 0x%02x COEF[0x%02x] = 0x%04x"
					% (t, cad, nid, coef_idx.get((cad, nid), -1), pl))
				continue
			if name.startswith("GET"):
				continue
			lines.append("%10.6f codec %d nid 0x%02x %s 0x%x" % (t, cad, nid,
				name, pl))
		d.code(lines, 400)
	unsol = sum(1 for _t, e, _d in ev if e == "hda_unsol_event")
	d.p("Unsolicited events: %d." % unsol)
	d.write(os.path.join(ref, "g8-audio.md"))


# --- group 10: Bluetooth LE ------------------------------------------------

BT_HEAD = re.compile(r"^([<>@=]) (.*?)\s+(?:#\d+ )?\[hci\d+\] (\d+\.\d+)$")


def bt_blocks(text):
	"""[(t, dir, header, [body lines])] from btmon text."""
	out = []
	for line in text.splitlines():
		m = BT_HEAD.match(line)
		if m:
			out.append([float(m.group(3)), m.group(1), m.group(2).strip(), []])
		elif out and line.strip():
			out[-1][3].append(line.strip())
	return out


def bt_fields(body, names):
	out = {}
	for line in body:
		k, _, v = line.partition(":")
		if k in names and k not in out:
			out[k] = v.strip()
	return out


def group10(cap, ref, _kmsg):
	d = Doc("Group 10: Bluetooth LE, two links (Linux reference)")
	text = rd(os.path.join(cap, "bt/btmon.txt"))
	if not text:
		d.p("No Bluetooth capture on this machine.")
		d.write(os.path.join(ref, "g10-bt.md"))
		return
	d.p("Compare R5's L2CAP endpoints, LE attribute client, pairing session "
		"and h2generic reception against each table.")
	d.p()
	blocks = bt_blocks(text)
	d.h("Controller")
	ctl = {}
	for t, _dr, head, body in blocks:
		for key in ("Read Local Version Information", "LE Read Buffer Size",
				"Read Buffer Size", "LE Read Maximum Data Length",
				"LE Read Accept List Size", "LE Read Local Supported Features",
				"Read BD ADDR", "LE Read Supported States"):
			# The command's name is on the first body line of its
			# "Command Complete" event.
			first = body[0] if body else ""
			if head.startswith("HCI Event") and key not in ctl and \
					first.startswith(key + " ("):
				ctl[key] = [l for l in body if ":" in l][:14]
	for key, lines in ctl.items():
		d.p("**%s**" % key)
		d.code(lines)
	d.h("Commands at controller start, in order")
	order = []
	for t, dr, head, body in blocks:
		if dr == "<" and head.startswith("HCI Command"):
			name = head.split(":", 1)[1].split("(")[0].strip()
			if "Scan" in name and order:
				break
			order.append(name)
	d.code("%3d %s" % (i + 1, n) for i, n in enumerate(order))
	d.h("LE links")
	rows = []
	for t, dr, head, body in blocks:
		if re.search(r"LE (Enhanced )?Connection Complete|LE Connection Update "
				r"Complete|LE Data Length Change|LE PHY Update Complete|"
				r"Disconnect Complete|Encryption Change", head) \
				or re.search(r"LE (Enhanced )?Connection Complete|Connection Update"
				r"|Data Length Change|PHY Update|Disconnect Complete|Encryption "
				r"Change", " ".join(body[:1])):
			f = bt_fields(body, ("Status", "Handle", "Role", "Connection interval",
				"Connection latency", "Supervision timeout", "Reason",
				"Max TX octets", "Max RX octets", "TX PHY", "RX PHY",
				"Encryption", "Peer address"))
			title = body[0] if body and head.startswith("HCI Event: LE Meta") \
				else head
			rows.append(("%.3f" % t, title.split("(")[0].strip(), "; ".join(
				"%s %s" % kv for kv in f.items())))
	d.table(("s", "event", "fields"), rows)
	d.h("L2CAP, ATT MTU and pairing")
	rows = []
	for t, dr, head, body in blocks:
		for i, line in enumerate(body):
			if re.match(r"(ATT: Exchange MTU|LE L2CAP: Connection Parameter|"
					r"L2CAP: Connection Parameter|SMP: Pairing (Request|Response)|"
					r"SMP: Security Request|LE L2CAP: LE Connection)", line):
				f = bt_fields(body[i + 1:i + 9], ("Client RX MTU", "Server RX MTU",
					"Min interval", "Max interval", "Peripheral latency",
					"Slave latency", "Timeout timeout", "Timeout multiplier",
					"IO capability", "OOB data", "Authentication requirement",
					"Max encryption key size", "Initiator key distribution",
					"Responder key distribution", "MTU", "MPS", "Credits",
					"Result"))
				rows.append(("%.3f" % t, dr, line.split("(")[0], "; ".join(
					"%s %s" % kv for kv in f.items())))
	d.table(("s", "dir", "message", "fields"), rows)
	d.h("Traffic under load")
	handles = collections.Counter()
	per_sec = collections.Counter()
	completed = 0
	for t, dr, head, body in blocks:
		if dr == ">" and head.startswith("ACL Data RX"):
			m = re.search(r"Handle (\d+)", head)
			if any("Handle Value Notification" in l for l in body):
				handles[m.group(1) if m else "?"] += 1
				per_sec[int(t)] += 1
		if "Number of Completed Packets" in head:
			completed += 1
	d.table(("connection handle", "notifications"), sorted(handles.items()))
	if per_sec:
		d.p("Most notifications in one second: %d; seconds with traffic: %d; "
			"Number of Completed Packets events: %d." % (max(per_sec.values()),
			len(per_sec), completed))
		d.p()
	d.h("Suspend, resume and reconnect")
	rows = []
	for t, dr, head, body in blocks:
		if re.search(r"Controller Suspend|Controller Resume|Device Connected|"
				r"Device Disconnected|Set Event Filter|LE Set Scan Enable|"
				r"LE Set Extended Scan Enable|Write Scan Enable", head):
			f = bt_fields(body, ("Suspend state", "Wake reason", "Reason",
				"Scanning", "Filter duplicates", "Scan enable"))
			rows.append(("%.3f" % t, dr, head.split("(")[0].strip(), "; ".join(
				"%s %s" % kv for kv in f.items())))
	d.table(("s", "dir", "message", "fields"), rows)
	d.code(rd(os.path.join(cap, "bt/connected-after-sleep.txt")).splitlines())
	for i in (1, 2):
		info = rd(os.path.join(cap, "bt/bt-info-%d.txt" % i))
		if info:
			d.h("Device %d" % i, 3)
			d.code(l for l in info.splitlines() if re.match(
				r"\s*(Appearance|Icon|Paired|Bonded|Trusted|Connected|UUID|"
				r"Modalias|LegacyPairing|AddressType)", l))
	d.write(os.path.join(ref, "g10-bt.md"))


# --- xHCI mmiotrace --------------------------------------------------------

CAP_REGS = {0: "CAPLENGTH/HCIVERSION", 4: "HCSPARAMS1", 8: "HCSPARAMS2",
	0xc: "HCSPARAMS3", 0x10: "HCCPARAMS1", 0x14: "DBOFF", 0x18: "RTSOFF",
	0x1c: "HCCPARAMS2"}
OP_REGS = {0: "USBCMD", 4: "USBSTS", 8: "PAGESIZE", 0x14: "DNCTRL",
	0x18: "CRCR_LO", 0x1c: "CRCR_HI", 0x30: "DCBAAP_LO", 0x34: "DCBAAP_HI",
	0x38: "CONFIG"}
BITS = {"USBCMD": {0: "RS", 1: "HCRST", 2: "INTE", 3: "HSEE", 7: "LHCRST",
	8: "CSS", 9: "CRS", 10: "EWE", 11: "EU3S", 13: "CME"},
	"USBSTS": {0: "HCH", 2: "HSE", 3: "EINT", 4: "PCD", 8: "SSS", 9: "RSS",
	10: "SRE", 11: "CNR", 12: "HCE"},
	"PORTSC": {0: "CCS", 1: "PED", 3: "OCA", 4: "PR", 9: "PP", 16: "LWS",
	17: "CSC", 18: "PEC", 19: "WRC", 20: "OCC", 21: "PRC", 22: "PLC",
	23: "CEC", 24: "CAS", 25: "WCE", 26: "WDE", 27: "WOE", 30: "DR", 31: "WPR"}}


def bitnames(reg, v):
	base = reg.split("[")[0]
	names = [n for b, n in BITS.get(base, {}).items() if v >> b & 1]
	if base == "PORTSC":
		names.append("PLS=%d" % ((v >> 5) & 0xf))
		names.append("speed=%d" % ((v >> 10) & 0xf))
	return " ".join(names)


def xhci(cap, ref):
	text = rd(os.path.join(cap, "xhci/mmiotrace.txt"))
	if not text:
		return "no xHCI mmiotrace"
	bar = None
	m = re.search(r"Memory at ([0-9a-f]+) \(64-bit", rd(os.path.join(cap,
		"xhci/lspci.txt")))
	if m:
		bar = int(m.group(1), 16)
	maps = {}
	acc = []
	for line in text.splitlines():
		f = line.split()
		if not f:
			continue
		if f[0] == "MAP" and len(f) >= 6:
			maps[f[2]] = (int(f[3], 16), int(f[5], 16))
		elif f[0] in ("R", "W") and len(f) >= 6:
			acc.append((f[0], float(f[2]), f[3], int(f[4], 16), int(f[5], 16)))
		elif f[0] == "MARK":
			acc.append(("MARK", float(f[1]), None, 0, " ".join(f[2:])))
	ids = [k for k, (phys, _l) in maps.items() if phys == bar] or list(maps)
	caplen = dboff = rtsoff = None
	out = []
	prev = None
	repeat = 0
	for kind, t, mid, addr, val in acc:
		if kind == "MARK":
			out.append("---- %s" % val)
			continue
		if mid not in ids:
			continue
		off = addr - maps[mid][0]
		if kind == "R" and off == 0 and caplen is None:
			caplen = val & 0xff
		if kind == "R" and off == 0x14 and dboff is None:
			dboff = val & ~3
		if kind == "R" and off == 0x18 and rtsoff is None:
			rtsoff = val & ~0x1f
		if caplen is None or off < caplen:
			name = CAP_REGS.get(off, "cap+0x%x" % off)
		elif dboff is not None and dboff <= off < dboff + 256 * 4:
			name = "DOORBELL[%d]" % ((off - dboff) // 4)
		elif rtsoff is not None and rtsoff <= off < rtsoff + 0x20 * 1025:
			r = off - rtsoff
			if r < 0x20:
				name = "MFINDEX" if r == 0 else "rt+0x%x" % r
			else:
				i, sub = divmod(r - 0x20, 0x20)
				name = "%s[%d]" % ({0: "IMAN", 4: "IMOD", 8: "ERSTSZ",
					0x10: "ERSTBA_LO", 0x14: "ERSTBA_HI", 0x18: "ERDP_LO",
					0x1c: "ERDP_HI"}.get(sub, "rt+0x%x" % sub), i)
		else:
			o = off - caplen
			if o in OP_REGS:
				name = OP_REGS[o]
			elif 0x400 <= o < 0x400 + 0x10 * 255:
				p, sub = divmod(o - 0x400, 0x10)
				name = "%s[%d]" % ({0: "PORTSC", 4: "PORTPMSC", 8: "PORTLI",
					0xc: "PORTHLPMC"}[sub], p + 1)
			else:
				name = "off+0x%x" % off
		line = "%s %-14s 0x%08x %s" % (kind, name, val, bitnames(name, val))
		if line == prev:
			repeat += 1
			continue
		if repeat:
			out.append("   (same %d more times)" % repeat)
			repeat = 0
		out.append("%12.6f %s" % (t, line))
		prev = line
	with open(os.path.join(ref, "xhci-sequence.txt"), "w") as f:
		f.write("xHCI at 0x%x, CAPLENGTH %s, DBOFF %s, RTSOFF %s\n" % (bar or 0,
			caplen, dboff, rtsoff))
		f.write("\n".join(out) + "\n")
	return "%d register accesses -> xhci-sequence.txt" % len(acc)


# --- main ------------------------------------------------------------------


def main():
	if len(sys.argv) not in (2, 3):
		sys.exit(__doc__)
	cap = sys.argv[1]
	ref = sys.argv[2] if len(sys.argv) == 3 else os.path.join(cap, "reference")
	os.makedirs(ref, exist_ok=True)
	kmsg = parse_kmsg(rd(os.path.join(cap, "kmsg.txt")))
	done = []
	for name, fn in (("g5-sleep.md", group5), ("g6-intel.md", group6),
			("g7-touch.md", group7), ("g8-audio.md", group8),
			("g10-bt.md", group10)):
		try:
			fn(cap, ref, kmsg)
			done.append((name, "written"))
		except Exception as e:	# one broken part does not stop the rest
			done.append((name, "FAILED: %r" % e))
	try:
		done.append(("xhci-sequence.txt", xhci(cap, ref)))
	except Exception as e:
		done.append(("xhci-sequence.txt", "FAILED: %r" % e))
	d = Doc("Linux reference: %s" % os.path.basename(os.path.normpath(cap)))
	d.code(rd(os.path.join(cap, "inventory/machine.txt")).splitlines())
	d.h("Steps that ran")
	d.code(l for l in rd(os.path.join(cap, "run.txt")).splitlines()
		if l.startswith(("== ", "R5 laptop", "copytoram", "audio:", "bt:",
			"sleep:", "xhci:", "saved to", "mask:")))
	d.h("Files")
	d.table(("file", "result"), done)
	d.write(os.path.join(ref, "index.md"))
	for name, res in done:
		print("%-18s %s" % (name, res))


if __name__ == "__main__":
	main()
