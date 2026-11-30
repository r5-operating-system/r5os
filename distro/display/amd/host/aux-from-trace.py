#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
"""Decode the DisplayPort AUX transactions of a Linux mmiotrace (DCN 2.1,
register AUX engine DP_AUX<n>) into a DPCD map for the PC test.

Display Core's AUX engine (dce_aux.c) writes the request bytes into
AUX_SW_DATA (bits 15:8, the first write with bit 31 set restarts the
index), starts it with AUX_SW_CONTROL bit 0, and reads the reply back from
AUX_SW_DATA after setting the read bit (bit 0): first the reply code, then
the data. Native reads (command 9) that were ACKed give the DPCD bytes.

    aux-from-trace.py <trace.txt> <bar base hex> <engine> > dpcd-edp.txt

Output: "address value" per DPCD byte (first value seen), and on stderr a
list of every transaction.
"""
import sys

# DP_AUX0 registers in BAR bytes on DCN 2.1: (0x34c0 + mm) * 4
AUX0_CONTROL = (0x34c0 + 0x1f51) * 4
AUX0_DATA = (0x34c0 + 0x1f56) * 4
AUX_STRIDE = 0x70 * 4   # DP_AUX1 - DP_AUX0 (0x1fc1 - 0x1f51) dwords

COMMANDS = {0x8: "native write", 0x9: "native read", 0x0: "i2c write",
    0x1: "i2c read", 0x4: "i2c write mot", 0x5: "i2c read mot"}


def main():
    trace, base, engine = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3])
    control = base + AUX0_CONTROL + engine * AUX_STRIDE
    data = base + AUX0_DATA + engine * AUX_STRIDE
    dpcd = {}
    request = []
    reply = None
    state = "idle"
    with open(trace, errors="replace") as f:
        for line in f:
            parts = line.split()
            if len(parts) < 6 or parts[0] not in ("R", "W"):
                continue
            addr = int(parts[4], 16)
            if addr not in (control, data):
                continue
            value = int(parts[5], 16)
            kind = parts[0]
            if addr == data and kind == "W":
                if value & 0x1:          # read back the reply
                    reply = []
                    state = "reply"
                    continue
                if state in ("sent", "reply"):
                    continue             # index setup before the read back
                if value & 0x80000000:   # index 0: a new request
                    request = []
                    state = "request"
                request.append((value >> 8) & 0xff)
            elif addr == control and kind == "W" and (value & 1):
                state = "sent"
            elif addr == data and kind == "R" and state == "reply":
                reply.append((value >> 8) & 0xff)
                if finish(request, reply, dpcd, parts[2]):
                    state = "idle"
    for a in sorted(dpcd):
        print("0x%05x 0x%02x" % (a, dpcd[a]))


def finish(request, reply, dpcd, time):
    if len(request) < 4 or not reply:
        return False
    cmd = request[0] >> 4
    address = ((request[0] & 0xf) << 16) | (request[1] << 8) | request[2]
    length = request[3] + 1
    code = reply[0] >> 4
    payload = reply[1:]
    # The reply grows one read at a time; record when it is complete.
    if cmd == 0x9 and code == 0 and len(payload) == length:
        for i, b in enumerate(payload):
            dpcd.setdefault(address + i, b)
        sys.stderr.write("%s read 0x%05x %d: %s\n" % (time, address, length,
            " ".join("%02x" % b for b in payload)))
        return True
    if cmd == 0x8 and len(reply) == 1:
        sys.stderr.write("%s write 0x%05x: %s (reply %x)\n" % (time, address,
            " ".join("%02x" % b for b in request[4:]), code))
        return True
    if code != 0:
        sys.stderr.write("%s %s 0x%05x: reply %x\n" % (time,
            COMMANDS.get(cmd, "cmd %x" % cmd), address, code))
        return True
    return False


if __name__ == "__main__":
    main()
