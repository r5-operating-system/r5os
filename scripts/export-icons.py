#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the R5 icon set to icons/ (owner, 21 and 26 Dec 2026).

The icons R5 drew or changed (docs/ICONS.md, docs/design/ICON-PERSPECTIVE.md)
live in the rdef, .hvif or C files the programs are built from. This script
copies each one to icons/hvif/<name>.hvif and writes icons/svg/<name>.svg
from the same bytes, so people can use them outside R5. The sources stay the
only place to change an icon: change the generator, then run this script.

The pebble and WavePebble 3D are not in the set: the pebble has one source
(AGENTS.md, "The pebble") and is GPL-3.0-or-later like distro/artwork. The
folders of Tracker (System, Downloads, Videos, Shared) are not in it either:
their folder has the Open Tracker license, not MIT.

A source that starts with "r5-apps:" is a file of the repository r5-apps.
With --apps and a checkout of it the script reads the icon there; without,
the copy in icons/hvif stays as it is and only its SVG is written or checked.

Usage (Windows Python or WSL, Python 3; --overview needs Pillow):

	py scripts/export-icons.py            # write icons/hvif and icons/svg
	py scripts/export-icons.py --check    # fail when a file differs
	py scripts/export-icons.py --overview # also write icons/overview.png
	py scripts/export-icons.py --apps ../r5-apps # also read the store apps

The SVG is a translation, not the renderer: HVIF paths, shape matrices and
transformers, linear and radial gradients and the non-zero fill map one to
one. A contour transformer becomes a stroke of the same paint (exact for a
growing contour), a perspective transformer is applied to the points and
control points, and diamond, conic and xy gradients become radial ones.
Shapes are taken at the level of detail of 64 pixels.
"""

from __future__ import annotations

import argparse
import importlib.util
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "icons"
APPS = "r5-apps:"		# a source in the repository r5-apps

# name, source, resource (None: the file is the icon), Haiku parts in it
ICONS = [
	("settings", "distro/settings/Settings.rdef", '0, "BEOS:ICON"', None),
	("screen", "distro/rest/src/preferences/screen/Screen.rdef", "vector_icon", None),
	("personalization", "distro/settings/personalization_icon.inc", None, None),
	("touchscreen", "distro/settings/touchscreen_icon.inc", None, None),
	("settings-theme", "distro/settings/page_icons.inc", "kThemeIcon", None),
	("settings-fonts", "distro/settings/page_icons.inc", "kFontsIcon",
		"the letter A (FontDemo)"),
	("settings-connections", "distro/settings/page_icons.inc", "kConnectionsIcon", None),
	("settings-discovery", "distro/settings/page_icons.inc", "kDiscoveryIcon", None),
	("settings-gamecontrollers", "distro/settings/page_icons.inc", "kGameControllersIcon",
		None),
	("terminal", "distro/rest/src/apps/terminal/Terminal.rdef", "vector_icon", None),
	("activitymonitor", "distro/rest/src/apps/activitymonitor/ActivityMonitor.rdef",
		"vector_icon", None),
	("screensaver", "distro/rest/src/preferences/screensaver/ScreenSaver.rdef",
		"vector_icon", None),
	("screenshot", "distro/desktop/src/apps/screenshot/ScreenshotApp.rdef",
		"vector_icon", None),
	("tv", "distro/rest/src/apps/tv/tv.rdef", "vector_icon", None),
	("soundrecorder", "distro/rest/src/apps/soundrecorder/SoundRecorder.rdef",
		"vector_icon", None),
	("showimage", "distro/rest/src/apps/showimage/ShowImage.rdef", "vector_icon", None),
	("serialconnect", "distro/rest/src/apps/serialconnect/SerialConnect.rdef",
		"vector_icon", None),
	("mediaconverter", "distro/rest/src/apps/mediaconverter/MediaConverter.rdef",
		"vector_icon", None),
	("patience", "distro/apps/patience/Patience.rdef", "vector_icon", None),
	("doubles", "distro/apps/doubles/Doubles.rdef", "vector_icon", None),
	("login", "distro/login/Login.rdef", "vector_icon",
		"the closed padlock (Action_Logout)"),
	("nvme-drive", "distro/desktop/src/kits/tracker/r5_nvme_drive_icon.h", None, None),
	("aomi", "distro/artwork/aomi-icon.hvif", None,
		"the WebPositive icon (surfer and globe)"),
	("writan", "distro/artwork/writan-icon.hvif", None, None),
	("sendan", "distro/artwork/sendan-icon.hvif", None, None),
	("appsolutely", "distro/apps/appsolutely/haikudepot/HaikuDepot.rdef",
		"vector_icon", "the green check of HaikuDepot"),
	("appsolutely-installed", "icons/hvif/appsolutely-installed.hvif", None, None),
	# the rest of the programs, settings and disks
	("backgrounds", "distro/desktop/src/preferences/backgrounds/Backgrounds.rdef",
		"vector_icon", "the brush (Backgrounds)"),
	("bluetooth", "distro/bluetooth/app/Bluetooth.rdef", "vector_icon", None),
	("bootmanager", "distro/rest/src/apps/bootmanager/BootManager.rdef", "vector_icon", None),
	("charactermap", "distro/rest/src/apps/charactermap/CharacterMap.rdef",
		"vector_icon", None),
	("codycam", "distro/rest/src/apps/codycam/CodyCam.rdef", "vector_icon", None),
	("cpuinfo", "distro/apps/cpuinfo/CPUInfo.rdef", "vector_icon", None),
	("deskbar", "distro/rest/src/apps/deskbar/Deskbar.rdef",
		"vector_icon", "the desk and the cubes (Deskbar)"),
	("devicemanager", "distro/apps/devicemanager/DeviceManager.rdef", "vector_icon", None),
	("disks", "distro/mime_db/application/x-vnd.be-root",
		'5, "META:ICON"', "the drive (mount_server)"),
	("drivesetup", "distro/rest/src/apps/drivesetup/DriveSetup.rdef",
		"vector_icon", "the drive (mount_server)"),
	("floppy-drive", "distro/desktop/src/kits/tracker/TrackerIcons.rdef", "R_FloppyIcon", None),
	("input", "distro/desktop/src/preferences/input/Input.rdef",
		"vector_icon", "the mouse (Input)"),
	("installer", "distro/rest/src/apps/installer/Installer.rdef",
		"vector_icon", "the box (Installer)"),
	("keymap", "distro/rest/src/preferences/keymap/Keymap.rdef",
		"vector_icon", "the Keymap icon, with a wider line"),
	("memory", "distro/apps/memory/Memory.rdef", "vector_icon", None),
	("midimonitor", "distro/apps/midimonitor/MidiMonitor.rdef", "vector_icon", None),
	("network", "distro/rest/src/preferences/network/Network.rdef",
		"vector_icon", "the globe (net_server)"),
	("networkstatus", "distro/rest/src/apps/networkstatus/NetworkStatus.rdef",
		"vector_icon", "the status light (NetworkStatus)"),
	("notifications", "distro/rest/src/preferences/notifications/Notifications.rdef",
		"vector_icon", None),
	("printers", "distro/rest/src/preferences/printers/Printers.rdef", "vector_icon", None),
	("problemreports", "distro/apps/problemreports/ProblemReports.rdef",
		"vector_icon", "the ladybug (debug_server)"),
	("quickpreview", "distro/apps/quickpreview/QuickPreview.rdef", "vector_icon", None),
	("remotedesktop", "distro/rest/src/apps/remotedesktop/RemoteDesktop.rdef",
		"vector_icon", None),
	("shortcuts", "distro/rest/src/preferences/shortcuts/Shortcuts.rdef",
		"vector_icon", "the keys (Shortcuts)"),
	("sounds", "distro/rest/src/preferences/sounds/Sounds.rdef", "vector_icon", None),
	("time", "distro/rest/src/preferences/time/Time.rdef", "vector_icon", None),
	("tracker", "distro/rest/src/apps/tracker/Tracker.rdef",
		"vector_icon", "the dog (Tracker)"),
	("virtualmemory", "distro/rest/src/preferences/virtualmemory/VirtualMemory.rdef",
		"vector_icon", None),
	("wifi", "distro/wifi/app/WiFi.rdef", "vector_icon", None),
	("recovery", "distro/rest/src/apps/recovery/Recovery.rdef",
		"vector_icon", "the drive (mount_server)"),
	# the servers and daemons
	("airplay_server", "distro/airplay/AirPlayServer.rdef", "vector_icon", None),
	("cast_server", "distro/cast/CastServer.rdef", "vector_icon", None),
	("app_server", "distro/desktop/src/servers/app/app_server.rdef",
		"vector_icon", "the three blocks (the program file type)"),
	("bluetooth_server", "distro/bluetooth/server/bluetooth_server.rdef", "vector_icon", None),
	("debug_server", "distro/rest/src/servers/debug/debug_server.rdef", "vector_icon", None),
	("dns_resolver_server", "distro/rest/src/add-ons/kernel/network/dns_resolver/server/dns_resolver_server.rdef",
		"vector_icon", None),
	("input_agent", "distro/rest/src/servers/input/InputAgent.rdef", "vector_icon", None),
	("input_server", "distro/rest/src/servers/input/input_server.rdef",
		"vector_icon", "the mouse (Input)"),
	("keystore_server", "distro/keystore/keystore_server.rdef",
		"vector_icon", "the padlock (keystore_server)"),
	("launchdaemon", "distro/rest/src/servers/launch/LaunchDaemon.rdef", "vector_icon", None),
	("mail_daemon", "distro/rest/src/servers/mail/mail_daemon.rdef", "vector_icon", None),
	("media_addon_server", "distro/media/src/servers/media_addon/media_addon_server.rdef",
		"vector_icon", None),
	("media_server", "distro/media/src/servers/media/media_server.rdef", "vector_icon", None),
	("midi_server", "distro/media/src/servers/midi/midi_server.rdef", "vector_icon", None),
	("mount_server", "distro/smb/src/servers/mount/mount_server.rdef", "vector_icon", None),
	("net_server", "distro/rest/src/servers/net/net_server.rdef",
		"vector_icon", "the globe (net_server)"),
	("nfs4_idmapper_server", "distro/rest/src/add-ons/kernel/file_systems/nfs4/idmapper/nfs4_idmapper_server.rdef",
		"vector_icon", None),
	("notification_server", "distro/rest/src/servers/notification/notification_server.rdef",
		"vector_icon", None),
	("osd_server", "distro/rest/src/servers/osd/osd_server.rdef", "vector_icon", None),
	("package_daemon", "distro/rest/src/servers/package/package_daemon.rdef",
		"vector_icon", None),
	("power_daemon", "distro/power/server/power_daemon.rdef", "vector_icon", None),
	("print_server", "distro/rest/src/servers/print/print_server.rdef", "vector_icon", None),
	("r5_thumbnailer", "distro/icons/thumbnailer/Thumbnailer.rdef", "vector_icon", None),
	("r5_vbox_clip", "distro/vboxclip/VBoxClip.rdef", "vector_icon", None),
	("registrar", "distro/desktop/src/servers/registrar/registrar.rdef", "vector_icon", None),
	("sudo_server", "distro/sudo/SudoServer.rdef", "vector_icon", None),
	("syslogdaemon", "distro/rest/src/servers/syslog_daemon/SyslogDaemon.rdef",
		"vector_icon", None),
	# file types
	("archive-7z", "distro/mime_db/application/x-7z-compressed",
		'6, "META:ICON"', "the folder (the folder file type)"),
	("archive-bz2", "distro/mime_db/application/x-bzip2",
		'6, "META:ICON"', "the folder (the folder file type)"),
	("archive-cab", "distro/mime_db/application/vnd.ms-cab-compressed",
		'5, "META:ICON"', "the folder (the folder file type)"),
	("archive-gz", "distro/mime_db/application/x-gzip",
		'6, "META:ICON"', "the folder (the folder file type)"),
	("archive-lha", "distro/mime_db/application/x-lharc",
		'6, "META:ICON"', "the folder (the folder file type)"),
	("archive-lz", "distro/mime_db/application/x-lzip",
		'6, "META:ICON"', "the folder (the folder file type)"),
	("archive-rar", "distro/mime_db/application/x-rar",
		'6, "META:ICON"', "the folder (the folder file type)"),
	("archive-tar", "distro/mime_db/application/x-tar",
		'6, "META:ICON"', "the folder (the folder file type)"),
	("archive-xar", "distro/mime_db/application/x-xar",
		'6, "META:ICON"', "the folder (the folder file type)"),
	("archive-xz", "distro/mime_db/application/x-xz",
		'6, "META:ICON"', "the folder (the folder file type)"),
	("archive-zip", "distro/mime_db/application/zip",
		'6, "META:ICON"', "the folder (the folder file type)"),
	("archive-zst", "distro/mime_db/application/zstd",
		'5, "META:ICON"', "the folder (the folder file type)"),
	("package-hpkg", "distro/mime_db/application/x-vnd.haiku-package",
		'7, "META:ICON"', "the three blocks (the program file type)"),
	("package-software", "distro/mime_db/application/x-scode-upkg", '7, "META:ICON"', None),
	("video-file", "distro/mime_db/video.super", '7, "META:ICON"', None),
	("font-ttf", "distro/mime_db/application/x-font-ttf",
		'6, "META:ICON"', "the sheet and the A (FontDemo)"),
	("font-otf", "distro/mime_db/application/x-font-otf",
		'6, "META:ICON"', "the sheet and the A (FontDemo)"),
	("font-woff", "distro/mime_db/application/font-woff",
		'6, "META:ICON"', "the sheet and the A (FontDemo)"),
	("e-book", "distro/mime_db/application/epub+zip",
		'6, "META:ICON"', None),
	("document-doc", "distro/mime_db/application/msword",
		'6, "META:ICON"', "the sheet (the PDF file type)"),
	("document-xls", "distro/mime_db/application/vnd.ms-excel",
		'6, "META:ICON"', "the sheet (the XLSX file type)"),
	("document-ppt", "distro/mime_db/application/vnd.ms-powerpoint",
		'6, "META:ICON"', "the sheet and the chart (the PPTX file type)"),
	# apps and games of the repository r5-apps
	("clipup", "r5-apps:clipup/src/ClipUp.icons.rdef", "vector_icon", None),
	("flood", "r5-apps:games/flood/Flood.rdef", "vector_icon", None),
	("nonogram", "r5-apps:games/nonogram/Nonogram.rdef", "vector_icon", None),
	("pecobeat", "r5-apps:pecobeat/src/PecoBeat.icons.rdef", "vector_icon", None),
	("r5todo", "r5-apps:todo/src/ToDo.icons.rdef", "vector_icon", None),
	("redrocks", "r5-apps:redrocks/RedRocks.rdef", "vector_icon", None),
	("rockfall", "r5-apps:games/rockfall/Rockfall.rdef", "vector_icon", None),
	("snake", "r5-apps:games/snake/Snake.rdef", "vector_icon", None),
	("towerup", "r5-apps:games/towerup/TowerUp.rdef", "vector_icon", None),
	("untangle", "r5-apps:games/untangle/Untangle.rdef", "vector_icon", None),
	# Postan and its sign-in windows (generate-postan-icons.py)
	("postan", "icons/hvif/postan.hvif", None, None),
	("postan-login", "icons/hvif/postan-login.hvif", None, None),
	("postan-browser", "icons/hvif/postan-browser.hvif", None,
		"the globe (net_server)"),
	("postan-code", "icons/hvif/postan-code.hvif", None, None),
	("postan-not-found", "icons/hvif/postan-not-found.hvif", None, None),
	# the icons in TowerUp, drawn for it here
	("towerup-lobby", "icons/hvif/towerup-lobby.hvif", None, None),
	("towerup-offices", "icons/hvif/towerup-offices.hvif", None, None),
	("towerup-hotel", "icons/hvif/towerup-hotel.hvif", None, None),
	("towerup-shops", "icons/hvif/towerup-shops.hvif", None, None),
	("towerup-services", "icons/hvif/towerup-services.hvif", None, None),
	("towerup-extras", "icons/hvif/towerup-extras.hvif", None, None),
	("towerup-demolish", "icons/hvif/towerup-demolish.hvif", None, None),
	("towerup-time", "icons/hvif/towerup-time.hvif", None, None),
	("towerup-money", "icons/hvif/towerup-money.hvif", None, None),
	("towerup-people", "icons/hvif/towerup-people.hvif", None, "two people (People)"),
	("towerup-clear", "icons/hvif/towerup-clear.hvif", None, None),
	("towerup-night", "icons/hvif/towerup-night.hvif", None, None),
	("towerup-cloudy", "icons/hvif/towerup-cloudy.hvif", None, None),
	("towerup-rain", "icons/hvif/towerup-rain.hvif", None, None),
	("towerup-snow", "icons/hvif/towerup-snow.hvif", None, None),
	("towerup-mood", "icons/hvif/towerup-mood.hvif", None, None),
	("towerup-rent", "icons/hvif/towerup-rent.hvif", None, None),
	("towerup-news", "icons/hvif/towerup-news.hvif", None, None),
	("towerup-fire", "icons/hvif/towerup-fire.hvif", None, None),
	("towerup-threat", "icons/hvif/towerup-threat.hvif", None, None),
	("towerup-angry", "icons/hvif/towerup-angry.hvif", None, None),
	("towerup-wish", "icons/hvif/towerup-wish.hvif", None, None),
	("towerup-unreachable", "icons/hvif/towerup-unreachable.hvif", None, None),
	("towerup-figures", "icons/hvif/towerup-figures.hvif", None, None),
	("towerup-wait", "icons/hvif/towerup-wait.hvif", None, None),
	("towerup-homes", "icons/hvif/towerup-homes.hvif", None, None),
	("towerup-food", "icons/hvif/towerup-food.hvif", None, None),
	("towerup-fun", "icons/hvif/towerup-fun.hvif", None, None),
	("towerup-building", "icons/hvif/towerup-building.hvif", None, None),
	("towerup-upkeep", "icons/hvif/towerup-upkeep.hvif", None, None),
	("towerup-energy", "icons/hvif/towerup-energy.hvif", None, None),
	("towerup-metro", "icons/hvif/towerup-metro.hvif", None, None),
	("towerup-underground", "icons/hvif/towerup-underground.hvif", None, None),
	("towerup-pause", "icons/hvif/towerup-pause.hvif", None, None),
	("towerup-speed-1", "icons/hvif/towerup-speed-1.hvif", None, None),
	("towerup-speed-2", "icons/hvif/towerup-speed-2.hvif", None, None),
	("towerup-speed-3", "icons/hvif/towerup-speed-3.hvif", None, None),
]


def _load(name, path):
	spec = importlib.util.spec_from_file_location(name, path)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


hvif = _load("measure_icons", ROOT / "docs/design/icon-perspective/measure_icons.py")


def read_icon(name, source, resource, apps):
	path = ROOT / source
	if source.startswith(APPS):
		path = (apps / source[len(APPS):] if apps
			else OUT / "hvif" / f"{name}.hvif")
	if path.suffix == ".hvif":
		return path.read_bytes()
	if path.suffix in (".inc", ".h"):
		text = path.read_text(encoding="utf-8")
		body = re.search((resource or "") + r"\[\]\s*=\s*\{(.*?)\};", text, re.S).group(1)
		data = bytes(int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})", body))
	else:
		found = [data for ident, data in hvif.vector_icons(path) if ident == resource]
		if len(found) != 1:
			sys.exit(f"export-icons: {source}: {len(found)} resources {resource!r}")
		data = found[0]
	if data[:4] != b"ncif":
		sys.exit(f"export-icons: {source}: not HVIF")
	return data


# --- SVG ---------------------------------------------------------------------

LOD_SCALE = 1.0
JOINS = {0: "miter", 1: "miter", 2: "round", 3: "bevel", 4: "miter"}
CAPS = {0: "butt", 1: "square", 2: "round"}


def number(value):
	text = f"{value:.3f}".rstrip("0").rstrip(".")
	return "0" if text in ("-0", "") else text


def colour(rgba):
	return "#%02x%02x%02x" % tuple(rgba[:3]), rgba[3] / 255.0


def visible(shape):
	lo, hi = shape["lod"]
	return lo <= LOD_SCALE < hi or (hi >= 3.99 and LOD_SCALE >= lo)


def path_data(icon, shape, index):
	path = icon["paths"][index]
	points = path["points"]
	if not points:
		return ""
	move = lambda p: hvif.transform_point(p, shape)
	out = ["M%s %s" % tuple(map(number, move(points[0][0])))]
	for p0, c0, c1, p1 in hvif.segments(path):
		if hvif.is_straight(p0, c0, c1, p1):
			out.append("L%s %s" % tuple(map(number, move(p1))))
		else:
			out.append("C" + " ".join(number(v) for p in (c0, c1, p1) for v in move(p)))
	if path["closed"]:
		out.append("Z")
	return "".join(out)


def paint(style, shape, gid, defs):
	stops = style["stops"]
	if "gradient" not in style:
		rgb, alpha = colour(stops[0][1])
		return rgb, alpha
	m, persp, sm = hvif.shape_transform(shape)
	total = hvif.multiply(hvif.multiply(style["matrix"], m), sm)
	matrix = "matrix(%s)" % " ".join(number(v) for v in total)
	stop_xml = []
	for offset, rgba in sorted(stops):
		rgb, alpha = colour(rgba)
		opacity = "" if alpha == 1 else f' stop-opacity="{number(alpha)}"'
		stop_xml.append(f'<stop offset="{number(offset / 255)}" stop-color="{rgb}"{opacity}/>')
	if style["gradient"] == 0:
		head = (f'<linearGradient id="{gid}" gradientUnits="userSpaceOnUse" '
			f'x1="-64" y1="0" x2="64" y2="0" gradientTransform="{matrix}">')
		tail = "</linearGradient>"
	else:
		head = (f'<radialGradient id="{gid}" gradientUnits="userSpaceOnUse" '
			f'cx="0" cy="0" r="64" gradientTransform="{matrix}">')
		tail = "</radialGradient>"
	defs.append(head + "".join(stop_xml) + tail)
	return f"url(#{gid})", 1.0


def to_svg(name, data):
	icon = hvif.parse(data)
	defs = []
	body = []
	for number_, shape in enumerate(icon["shapes"]):
		if not visible(shape) or shape["style"] >= len(icon["styles"]):
			continue
		d = "".join(path_data(icon, shape, i) for i in shape["paths"]
			if i < len(icon["paths"]))
		if not d:
			continue
		fill, alpha = paint(icon["styles"][shape["style"]], shape, f"g{number_}", defs)
		scale = hvif._scale(shape)
		stroke = [t for t in shape["transformers"] if t[0] == "stroke"]
		contour = [t for t in shape["transformers"] if t[0] == "contour" and t[1] > 0]
		attrs = []
		if stroke:
			_, width, join, cap = stroke[0]
			attrs.append(f'fill="none" stroke="{fill}" stroke-width="{number(width * scale)}" '
				f'stroke-linejoin="{JOINS.get(join, "miter")}" '
				f'stroke-linecap="{CAPS.get(cap, "butt")}"')
		else:
			attrs.append(f'fill="{fill}"')
			if contour:
				attrs.append(f'stroke="{fill}" stroke-width="{number(contour[0][1] * scale)}" '
					'stroke-linejoin="round"')
		element = f'<path d="{d}" {" ".join(attrs)}/>'
		if alpha < 1:
			# one opacity for fill and stroke together, as the renderer
			# covers the grown area once
			element = f'<g opacity="{number(alpha)}">{element}</g>'
		body.append(element)
	return ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->\n"
		"<!-- SPDX-License-Identifier: MIT -->\n"
		f"<!-- R5 icon {name}, written by scripts/export-icons.py from "
		f"icons/hvif/{name}.hvif -->\n"
		'<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64" '
		'viewBox="0 0 64 64" fill-rule="nonzero">\n'
		+ ("<defs>" + "".join(defs) + "</defs>\n" if defs else "")
		+ "\n".join(body) + "\n</svg>\n")


# --- overview ----------------------------------------------------------------

def overview(icons):
	from PIL import Image, ImageDraw, ImageFont

	width, height = 1600, 900
	columns, side = 20, 68
	image = Image.new("RGB", (width, height))
	draw = ImageDraw.Draw(image)
	top, bottom = (246, 248, 251), (222, 228, 236)
	for y in range(height):
		t = y / (height - 1)
		draw.line([(0, y), (width, y)], fill=tuple(
			round(a + (b - a) * t) for a, b in zip(top, bottom)))
	bold = ImageFont.truetype(str(ROOT / "distro/fonts/manrope/manrope-bold.ttf"), 44)
	draw.text((width / 2, 68), "R5 Operating System", font=bold, fill=(30, 34, 42),
		anchor="mm")
	rows = (len(icons) + columns - 1) // columns
	cell_w, cell_h = 78, 92
	x0 = (width - columns * cell_w) / 2
	y0 = 110 + (height - 130 - rows * cell_h) / 2 + (cell_h - side) / 2
	for index, data in enumerate(icons):
		row, column = divmod(index, columns)
		in_row = min(columns, len(icons) - row * columns)
		x = x0 + (columns - in_row) * cell_w / 2 + column * cell_w
		y = y0 + row * cell_h
		picture = hvif.render(hvif.parse(data), side)
		image.paste(picture, (round(x + (cell_w - side) / 2), round(y)), picture)
	return image


def main():
	parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
	parser.add_argument("--check", action="store_true",
		help="fail when icons/hvif or icons/svg differs from the sources")
	parser.add_argument("--overview", action="store_true",
		help="also write icons/overview.png (needs Pillow)")
	parser.add_argument("--apps", type=pathlib.Path,
		help="a checkout of r5-apps, to read the icons of the store apps from")
	args = parser.parse_args()

	stale = []
	icons = []
	for name, source, resource, _ in ICONS:
		data = read_icon(name, source, resource, args.apps)
		icons.append(data)
		for path, content in ((OUT / "hvif" / f"{name}.hvif", data),
				(OUT / "svg" / f"{name}.svg", to_svg(name, data).encode())):
			old = path.read_bytes() if path.exists() else None
			if old == content:
				continue
			if args.check:
				stale.append(path.relative_to(ROOT).as_posix())
				continue
			path.parent.mkdir(parents=True, exist_ok=True)
			path.write_bytes(content)
			print("wrote", path.relative_to(ROOT).as_posix())
	known = {f"{name}.{kind}" for name, *_ in ICONS for kind in ("hvif", "svg")}
	for kind in ("hvif", "svg"):
		for path in sorted((OUT / kind).glob(f"*.{kind}")):
			if path.name not in known:
				stale.append(path.relative_to(ROOT).as_posix() + " (not in ICONS)")
	if stale:
		print("export-icons: out of date, run scripts/export-icons.py:", file=sys.stderr)
		for path in stale:
			print("  " + path, file=sys.stderr)
		return 1
	if args.overview:
		overview(icons).save(OUT / "overview.png", optimize=True)
		print("wrote icons/overview.png")
	return 0


if __name__ == "__main__":
	sys.exit(main())
