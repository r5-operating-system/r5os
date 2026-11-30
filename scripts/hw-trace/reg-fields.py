#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Decode register values into fields with a Linux *_sh_mask.h
# (docs/HARDWARE-BRINGUP.md). Instance numbers are mapped to instance 0,
# the way the sh_mask headers name fields.
#
#   reg-fields.py dcn_2_1_0_sh_mask.h DIG1_DIG_BE_CNTL=0x10030200 ...
import re
import sys

m = {}
for line in open(sys.argv[1]):
    r = re.match(r"#define\s+(\w+?)__(\w+?)(__SHIFT|_MASK)\s+(0x[0-9a-fA-F]+|\d+)L?", line)
    if r:
        f = m.setdefault(r.group(1), {}).setdefault(r.group(2), {})
        f["S" if r.group(3) == "__SHIFT" else "M"] = int(r.group(4), 0)


def norm(reg):
    reg = re.sub(r"^(DIG|ODM|OTG|FMT|VTG|DPG|OPP_PIPE|HUBP|HUBPREQ|HUBPRET|DPP_TOP|CM|DSCL|MPCC|OPPBUF|DP_AUX|HPD)[0-9]",
        r"\g<1>0", reg)
    return re.sub(r"PHYPLL[B-E]", "PHYPLLA", reg)


for arg in sys.argv[2:]:
    reg, val = arg.split("=")
    v = int(val, 16)
    fields = m.get(norm(reg))
    if not fields:
        print("%-34s %-11s (no field info)" % (reg, val))
        continue
    out = ["%s=%#x" % (n, (v & d["M"]) >> d["S"])
        for n, d in sorted(fields.items(), key=lambda x: x[1].get("S", 0))
        if "M" in d and "S" in d and (v & d["M"])]
    print("%-34s %-11s %s" % (reg, val, " ".join(out)))
