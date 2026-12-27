#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""What an FFmpeg package can do, read from its libraries.

usage: ffmpeg-formats.py <lib folder> [<lib folder to compare with>]

The folder is the lib folder of an unpacked ffmpeg package for x86_64 (R5's
or HaikuPorts'). The lists come from the tables inside the libraries, the
same ones that av_codec_iterate() and the like walk through, so they say what
was built and not what configure was asked for. Nothing is run.

With one folder it prints every list. With two it prints what the second one
does not have ("-") and what it has more ("+"). Exit 1 when something is
gone. docs/FFMPEG.md says when to use it.
"""
import glob
import os
import struct
import sys


class Elf:
	"""The parts of a 64-bit little-endian ELF library that we need."""

	def __init__(self, path):
		with open(path, "rb") as file:
			self.data = file.read()
		if self.data[:6] != b"\x7fELF\x02\x01":
			sys.exit("%s: not a 64-bit ELF file" % path)
		self.path = path
		at, = struct.unpack_from("<Q", self.data, 0x20)
		size, count = struct.unpack_from("<HH", self.data, 0x36)
		self.segments = []
		for i in range(count):
			kind, _, offset, address, _, length = struct.unpack_from(
				"<IIQQQQ", self.data, at + i * size)
			if kind == 1:
				self.segments.append((address, offset, length))
		at, = struct.unpack_from("<Q", self.data, 0x28)
		size, count = struct.unpack_from("<HH", self.data, 0x3a)
		sections = [struct.unpack_from("<IIQQQQIIQQ", self.data, at + i * size)
			for i in range(count)]
		self.symbols = {}
		self.pointers = {}
		for section in sections:
			kind, start, length = section[1], section[4], section[5]
			if kind == 11:
				names = sections[section[6]][4]
				for i in range(start, start + length, 24):
					name, _, _, _, value, extent = struct.unpack_from(
						"<IBBHQQ", self.data, i)
					end = self.data.index(b"\0", names + name)
					self.symbols[self.data[names + name:end].decode()] \
						= (value, extent)
			elif kind == 4:
				for i in range(start, start + length, 24):
					where, info, addend = struct.unpack_from("<QQq", self.data, i)
					if info & 0xffffffff == 8:
						self.pointers[where] = addend

	def offset(self, address):
		for start, offset, length in self.segments:
			if start <= address < start + length:
				return address - start + offset
		sys.exit("%s: address %#x is not in the file" % (self.path, address))

	def read(self, address, length):
		offset = self.offset(address)
		return self.data[offset:offset + length]

	def string(self, address):
		offset = self.offset(address)
		return self.data[offset:self.data.index(b"\0", offset)].decode()

	def code(self, function):
		return self.read(*self.symbols[function])

	def tables(self, function):
		"""The addresses that a function takes, in order."""
		address = self.symbols[function][0]
		code = self.code(function)
		for i in range(len(code) - 6):
			# lea offset(%rip), register
			if code[i] & 0xfb == 0x48 and code[i + 1] == 0x8d \
				and code[i + 2] & 0xc7 == 0x05:
				yield address + i + 7 + struct.unpack_from("<i", code, i + 3)[0]

	def table(self, function):
		"""The entries of the pointer table that a function walks through."""
		for at in self.tables(function):
			if at not in self.pointers:
				continue
			entries = []
			while at in self.pointers:
				entries.append(self.pointers[at])
				at += 8
			return entries
		sys.exit("%s: no table in %s()" % (self.path, function))

	def codec_names(self):
		"""The name of each codec number. A number can move to another codec
		in a new major version, a name does not."""
		for at in self.tables("avcodec_descriptor_next"):
			names = {}
			# int id, int type, name, long name, int props, two pointers
			while at + 8 in self.pointers and at + 16 in self.pointers:
				number, = struct.unpack("<I", self.read(at, 4))
				names[number] = self.string(self.pointers[at + 8])
				at += 48
			if len(names) > 100:
				return names
		sys.exit("%s: no codec names" % self.path)

	def names(self, function):
		return {self.string(self.pointers[entry]) for entry in self.table(function)}


def library(folder, name):
	for pattern in ("lib%s.so.*.*", "lib%s_r5.so.*.*"):
		found = glob.glob(os.path.join(folder, pattern % name))
		if len(found) == 1:
			return Elf(found[0])
	sys.exit("%s: no lib%s" % (folder, name))


def decoder_test(elf):
	"""av_codec_is_decoder(), as FFmpeg 6 and FFmpeg 8 have it."""
	code = elf.code("av_codec_is_decoder")
	at = code.find(b"\x0f\xb6\x47")
	if at >= 0 and code[at + 4:at + 7] == b"\x83\xe0\x01":
		where = code[at + 3]
		return lambda entry: elf.read(entry + where, 1)[0] & 1 != 0
	at = code.find(b"\x0f\xb6\x57")
	if at >= 0 and b"\x83\xe0\xe0\x3c\x40" in code and b"\x80\xfa\x3f" in code:
		where = code[at + 3]
		return lambda entry: elf.read(entry + where, 1)[0] >> 5 <= 2
	sys.exit("%s: av_codec_is_decoder() is new, read it" % elf.path)


def lists(folder):
	codec = library(folder, "avcodec")
	form = library(folder, "avformat")
	is_decoder = decoder_test(codec)
	result = {"decoders": set(), "encoders": set()}
	chosen = {"decoders": {}, "encoders": {}}
	ids = codec.codec_names()
	for entry in codec.table("av_codec_iterate"):
		name = codec.string(codec.pointers[entry])
		at, can = struct.unpack("<II", codec.read(entry + 20, 8))
		kind = "decoders" if is_decoder(entry) else "encoders"
		result[kind].add(name)
		# avcodec_find_decoder(): the first one, an experimental one last.
		experimental = can & 0x200 != 0
		had = chosen[kind].get(ids[at])
		if had is None or had[0] and not experimental:
			chosen[kind][ids[at]] = (experimental, name)
	result["parsers"] = set()
	for entry in codec.table("av_parser_iterate"):
		for number in struct.unpack("<7I", codec.read(entry, 28)):
			if number != 0:
				result["parsers"].add(ids[number])
	result["bitstream filters"] = codec.names("av_bsf_iterate")
	result["demuxers"] = form.names("av_demuxer_iterate")
	result["muxers"] = form.names("av_muxer_iterate")
	result["protocols"] = form.names("avio_enum_protocols")
	result["filters"] = library(folder, "avfilter").names("av_filter_iterate")
	return result, chosen


def main():
	if len(sys.argv) not in (2, 3):
		sys.exit(__doc__)
	first, first_chosen = lists(sys.argv[1])
	if len(sys.argv) == 2:
		for kind, names in first.items():
			print("%s (%d)\n  %s" % (kind, len(names), " ".join(sorted(names))))
		return 0
	second, second_chosen = lists(sys.argv[2])
	lost = False
	for kind, names in first.items():
		print("%s: %d, then %d" % (kind, len(names), len(second[kind])))
		for sign, some in (("-", names - second[kind]), ("+", second[kind] - names)):
			if some:
				print("  %s %s" % (sign, " ".join(sorted(some))))
		lost = lost or names - second[kind]
	print("what avcodec_find_decoder() and avcodec_find_encoder() give")
	for kind, codecs in first_chosen.items():
		for codec, (_, name) in sorted(codecs.items()):
			now = second_chosen[kind].get(codec)
			if now is None or now[1] != name:
				print("  %s for %s: %s, then %s" % (kind[:-1], codec, name,
					"nothing" if now is None
					else now[1] + (" (experimental)" if now[0] else "")))
	return 1 if lost else 0


if __name__ == "__main__":
	sys.exit(main())
