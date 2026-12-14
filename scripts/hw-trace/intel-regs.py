#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Write a register name table for mmio-decode.py --names from Linux i915
# headers (docs/design/INTEL-GPU-PLAN.md, step T). The headers are facts
# (offsets and names); they are read, not copied into R5.
#
#   intel-regs.py <linux>/drivers/gpu/drm/i915 > intel-names.txt
#
# Reads i915_reg.h, gt/intel_gt_regs.h, gt/intel_engine_regs.h and the
# display register headers when present. A plain "#define NAME _MMIO(0x..)"
# gives one name. An engine register "#define NAME(base) _MMIO((base) + 0x..)"
# is written once per engine of Gen 9 (rcs0, bcs0, vcs0, vcs1, vecs0), as
# NAME[rcs0]. Parameterized registers other than (base) are left out.
# Output: "0xOFFSET NAME" lines, first name wins.
import os
import re
import sys

ENGINES = [("rcs0", 0x2000), ("bcs0", 0x22000), ("vcs0", 0x12000),
	("vcs1", 0x1c000), ("vecs0", 0x1a000)]
FILES = ["gt/intel_engine_regs.h", "gt/intel_gt_regs.h", "i915_reg.h",
	"display/intel_display_regs.h", "display/intel_dmc_regs.h",
	"display/skl_watermark_regs.h", "display/intel_dpll_mgr.h",
	"display/intel_backlight_regs.h", "display/intel_dp_aux_regs.h",
	"display/intel_psr_regs.h", "display/intel_fbc_regs.h",
	"display/intel_ddi_buf_trans.h", "display/intel_cdclk.h",
	"display/intel_display_power_well.h", "display/vlv_dsi_pll_regs.h",
	"display/intel_snps_phy_regs.h", "display/intel_mg_phy_regs.h",
	"display/intel_combo_phy_regs.h", "display/intel_pps_regs.h",
	"display/intel_gmbus_regs.h", "display/intel_lspcon.h",
	"display/intel_vrr_regs.h", "display/intel_color_regs.h"]

# Indexed tables (NAME(i) _MMIO(0x.. + (i) * 4)) of Gen 9: MOCS per
# engine, the L3 MOCS, and the per-engine whitelist RING_FORCE_TO_NONPRIV.
TABLES = [("GEN9_GFX_MOCS", 0xc800, 64), ("GEN9_MFX0_MOCS", 0xc900, 64),
	("GEN9_MFX1_MOCS", 0xca00, 64), ("GEN9_VEBOX_MOCS", 0xcb00, 64),
	("GEN9_BLT_MOCS", 0xcc00, 64), ("GEN9_LNCFCMOCS", 0xb020, 32)]
for i in range(4):
	# GEN8_GT_ISR/IMR/IIR/IER(which), i915_reg.h: 0x44300 + 0x10 * which.
	for j, part in enumerate(("ISR", "IMR", "IIR", "IER")):
		TABLES.append(("GEN8_GT_%s(%u)" % (part, i), 0x44300 + 0x10 * i + 4 * j, 1))
for i in range(32):
	TABLES.append(("FENCE_REG_GEN6_LO(%u)" % i, 0x100000 + 8 * i, 1))
	TABLES.append(("FENCE_REG_GEN6_HI(%u)" % i, 0x100004 + 8 * i, 1))
for tag, base in ENGINES:
	TABLES.append(("RING_FORCE_TO_NONPRIV[%s]" % tag, base + 0x4d0, 12))

plain = re.compile(r"#define\s+(\w+)\s+_MMIO\(\s*(0x[0-9a-fA-F]+)\s*\)")
engine = re.compile(
	r"#define\s+(\w+)\(base\)\s+_MMIO\(\(base\)\s*\+\s*(0x[0-9a-fA-F]+)\)")
# The tables go first: on Gen 9, 0xb020.. is the L3 MOCS table, even where
# an older Gen 7 name sits on the same offset.
names = {}
for name, base, count in TABLES:
	for i in range(count):
		names.setdefault(base + 4 * i,
			name if count == 1 else "%s(%u)" % (name, i))
for rel in FILES:
	path = os.path.join(sys.argv[1], rel)
	if not os.path.exists(path):
		continue
	for line in open(path, encoding="utf-8", errors="replace"):
		m = plain.search(line)
		if m:
			names.setdefault(int(m.group(2), 16), m.group(1))
			continue
		m = engine.search(line)
		if m:
			off = int(m.group(2), 16)
			for tag, base in ENGINES:
				names.setdefault(base + off, "%s[%s]" % (m.group(1), tag))
for off in sorted(names):
	print("%#x %s" % (off, names[off]))
