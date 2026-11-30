#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# The register list for the display state dump (docs/HARDWARE-BRINGUP.md,
# "State dump"; HDMI round 14). Linux and R5 read the same registers, so the
# two states can be diffed register by register. The mmiotrace shows only
# what the CPU writes; what the SMU and the DMCUB firmware change in the
# display block only shows up in the state.
#
# The list: every register of amdgpu's dcn_2_1_0_offset.h (all instances,
# BASE_IDX 0 to 4 with the DCN 2.1 bases 0x12, 0xc0, 0x34c0, 0x9000,
# 0x2403c00: DCN, DCCG, DENTIST, DIO, DMCUB), the VBIOS/SMU mailbox (MP1
# C2PMSG_32 to C2PMSG_95) and the GC memory-controller registers R5 reads
# for the display aperture and VM 0 (MC_VM_FB_*, AGP, VM_CONTEXT0 page
# table). Data ports that advance on a read (LUT, RAM, coefficient and FIFO
# data) are left out: a dump must not change the state it reads.
#
# Every register also gets a class and an instance, so a dump reads a block
# only when it is powered and clocked (round 14: reading every instance of
# every block hard-locked Linux; a read of a power-gated or unclocked block
# stalls the bus, the same signature as R5's 139 ms 0xffffffff reads):
#   global   always read (DCCG, DENTIST, DCHUBBUB, DCN_VM, DCHVM, DMCUB,
#            DMU, DIO, the DC_ GPIO/HPD/I2C/AUX blocks, MPC, MP1, GC)
#   pipe N   HUBP/HUBPREQ/HUBPRET/CURSOR/DPP/CNVC/CM/DSCL of pipe N: only
#            when DOMAIN(2N) and DOMAIN(2N+1) are powered and the HUBP and
#            DPP clocks of pipe N are on
#   otg N    OTG/ODM/OPP/FMT/DPG/OPPBUF/VTG of instance N: only when OTG N
#            runs (OTG_MASTER_EN)
#   dig N    DIG/DP/AFMT/HDMI/DME/DPCS of link N: only for the links the
#            dump is told are connected (default 0, the panel, and 1, HDMI)
#   dsc N    DSC N: only when its power domain (16 + N) is on
#   skip     never read, with the reason (writeback, audio endpoints, VGA,
#            blocks this ASIC does not use)
# Usage:
#   state-regs.py <dcn_2_1_0_offset.h> --list regs-state.txt
#   state-regs.py <dcn_2_1_0_offset.h> --header dcn21_state_regs.h
# The list is "<name> 0x<offset> <class> <instance>" per line (instance -1
# for global and skip); the header has the same as numbers.

import argparse
import re
import sys

BASES = [0x12, 0xC0, 0x34C0, 0x9000, 0x2403C00]
SKIP = re.compile(r'(DATA|_LUT_|LUT_DATA|_RAM_|COEF_RAM|FIFO|_PORT$|'
                  r'AZALIA_F0_CODEC_ENDPOINT_DATA|_INDEX_DATA)')
# GC (GFX 9.3) MC registers R5 reads (dcn21_regs.h DCN21_GC_BYTES, base 0x2000
# dwords): FB location, FB offset, AGP, VM_CONTEXT0 page table start/end/base.
GC = {
    'GC_MC_VM_FB_OFFSET': 0x96b,
    'GC_MC_VM_FB_LOCATION_BASE': 0x980,
    'GC_MC_VM_FB_LOCATION_TOP': 0x981,
    'GC_MC_VM_AGP_TOP': 0x982,
    'GC_MC_VM_AGP_BOT': 0x983,
    'GC_MC_VM_AGP_BASE': 0x984,
    'GC_VM_CONTEXT0_PAGE_TABLE_BASE_ADDR_LO32': 0x8eb,
    'GC_VM_CONTEXT0_PAGE_TABLE_BASE_ADDR_HI32': 0x8ec,
    'GC_VM_CONTEXT0_PAGE_TABLE_START_ADDR_LO32': 0x90b,
    'GC_VM_CONTEXT0_PAGE_TABLE_START_ADDR_HI32': 0x90c,
    'GC_VM_CONTEXT0_PAGE_TABLE_END_ADDR_LO32': 0x92b,
    'GC_VM_CONTEXT0_PAGE_TABLE_END_ADDR_HI32': 0x92c,
}


PIPE = re.compile(r'^(HUBP|HUBPREQ|HUBPRET|DPP_TOP|CNVC_CFG|CNVC_CUR|CM|DSCL|'
                  r'CURSOR0_)(\d+)_')
OTG = re.compile(r'^(OTG|ODM|OPP_PIPE|OPP_PIPE_CRC|OPPBUF|FMT|DPG|VTG|OPP_TOP)(\d+)_')
DIG = re.compile(r'^(DIG|DP|DME|DPCSSYS_CR|DPCSTX|RDPCSTX|DPCS)(\d+)_')
DSC = re.compile(r'^(DSC|DSCC|DSCCIF|DSCRM|DSC_TOP)(\d+)_')
SKIP_BLOCKS = [
    (re.compile(r'^(DWB|DWBCP|MMHUBBUB|MCIF_WB|WB|WBSCL|DCDBG|DC_PERFMON)'),
     'writeback and performance counters: not used'),
    (re.compile(r'^(AZF|AZALIA|AZ)'), 'audio endpoints: indirect, not the picture'),
    (re.compile(r'^(VGA|D\dVGA)'), 'VGA: not used'),
    (re.compile(r'^(DSCL\d+_LB_)'), None),
]
GLOBAL = re.compile(
    r'^(DCCG|DENTIST|DCHUBBUB|DCN_VM|DCHVM|DMCUB|DMU|DIO|DC_|DCIO|DCFE|MPC_|MPCC|'
    r'MPCC_OGAM|DOMAIN|DPPCLK|DISPCLK|DCFCLK|REFCLK|MICROSECOND|MILLISECOND|'
    r'PHYPLL|PHYASYMCLK|PHYBSYMCLK|PHYCSYMCLK|PHYDSYMCLK|PHYESYMCLK|SYMCLK|'
    r'OTG_GLOBAL|ODM_GLOBAL|HPD|DP_AUX|DC_GPIO|DC_I2C|GENERIC|BL|PHY_AUX|'
    r'DCRX|DIG_SOFT|DMCU|DCHUB|HUBBUB|PIPE|OTG\d+_PIXEL|DPREFCLK|DSCCLK|'
    r'MILLISECOND|DTBCLK|DP_DTO|AUDIO_DTO|DCCG_|DC_PINSTRAPS|DIO_|DMU_|'
    r'MP1_SMN|GC_)')


def classify(name):
    for pattern, why in SKIP_BLOCKS:
        if why and pattern.search(name):
            return 'skip', -1, why
    m = PIPE.match(name)
    if m:
        return 'pipe', int(m.group(2)), None
    m = DSC.match(name)
    if m:
        return 'dsc', int(m.group(2)), None
    m = OTG.match(name)
    if m:
        return 'otg', int(m.group(2)), None
    m = DIG.match(name)
    if m:
        return 'dig', int(m.group(2)), None
    if GLOBAL.match(name):
        return 'global', -1, None
    return 'skip', -1, 'a block the dump does not know: not read'


def registers(path):
    text = open(path, encoding='utf-8', errors='replace').read()
    off, idx = {}, {}
    for m in re.finditer(r'#define\s+mm(\w+?)(_BASE_IDX)?\s+(0x[0-9a-fA-F]+|\d+)\b',
                         text):
        name, base, value = m.group(1), m.group(2), int(m.group(3), 0)
        if base:
            idx[name] = value
        else:
            off[name] = value
    regs = {}
    for name, value in off.items():
        if name not in idx or idx[name] >= len(BASES) or SKIP.search(name):
            continue
        byte = (BASES[idx[name]] + value) * 4
        if byte < 0x80000:		# inside the mapped 512 KiB of BAR5
            regs.setdefault(byte, name)
    for n in range(32, 96):
        regs.setdefault((0x16000 + 0x260 + (n - 32)) * 4, 'MP1_SMN_C2PMSG_%d' % n)
    for name, reg in GC.items():
        regs.setdefault((0x2000 + reg) * 4, name)
    return sorted(regs.items())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('offsets')
    ap.add_argument('--list')
    ap.add_argument('--header')
    a = ap.parse_args()
    regs = registers(a.offsets)
    if a.list:
        with open(a.list, 'w', encoding='utf-8', newline='\n') as f:
            for byte, name in regs:
                kind, inst, why = classify(name)
                f.write('%s 0x%05x %s %d\n' % (name, byte, kind, inst))
    if a.header:
        with open(a.header, 'w', encoding='utf-8', newline='\n') as f:
            f.write('/*\n * SPDX-License-Identifier: MIT\n'
                    ' * Copyright 2026 R5OS Contributors\n *\n'
                    ' * GENERATED by scripts/hw-trace/state-regs.py from amdgpu\'s\n'
                    ' * dcn_2_1_0_offset.h (MIT). Do not edit; regenerate.\n'
                    ' * Byte offsets in the register BAR of the display state\n'
                    ' * dump, the same list Linux\'s dump reads.\n */\n')
            f.write('#ifndef DCN21_STATE_REGS_H\n#define DCN21_STATE_REGS_H\n\n\n')
            kinds = ['global', 'pipe', 'otg', 'dig', 'dsc', 'skip']
            f.write('// kind: 0 global, 1 pipe, 2 otg, 3 dig, 4 dsc, 5 skip\n')
            f.write('struct dcn21_state_reg {\n\tuint32\toffset;\n'
                    '\tuint8\tkind;\n\tint8\tinstance;\n};\n\n')
            f.write('static const dcn21_state_reg kDcn21StateRegs[] = {\n')
            for byte, name in regs:
                kind, inst, why = classify(name)
                f.write('\t{ 0x%05x, %d, %d },\n' % (byte, kinds.index(kind), inst))
            f.write('};\n\n')
            # The gate registers, the same ones state-dump.py reads by name.
            byname = {name: byte for byte, name in regs}

            def table(cname, fmt, count, comment):
                f.write('// %s\n' % comment)
                f.write('static const uint32 %s[%d] = {\n' % (cname, count))
                values = ['0x%05x' % byname.get(fmt % n, 0) for n in range(count)]
                for i in range(0, count, 8):
                    f.write('\t' + ', '.join(values[i:i + 8]) + ',\n')
                f.write('};\n\n')
            table('kDcn21StateDomainStatus', 'DOMAIN%d_PG_STATUS', 19,
                  'DOMAIN<n>_PG_STATUS (0: no such domain); bits 31:30, 0 = on')
            table('kDcn21StateHubpClock', 'HUBP%d_HUBP_CLK_CNTL', 4,
                  'HUBP<n>_HUBP_CLK_CNTL, bit 0 HUBP_CLOCK_ENABLE')
            table('kDcn21StateDppControl', 'DPP_TOP%d_DPP_CONTROL', 4,
                  'DPP_TOP<n>_DPP_CONTROL, bit 4 DPP_CLOCK_ENABLE')
            table('kDcn21StateOtgControl', 'OTG%d_OTG_CONTROL', 4,
                  'OTG<n>_OTG_CONTROL, bit 0 OTG_MASTER_EN')
            f.write('\n#endif\t// DCN21_STATE_REGS_H\n')
    counts = {}
    for byte, name in regs:
        kind = classify(name)[0]
        counts[kind] = counts.get(kind, 0) + 1
    print('%d registers: %s' % (len(regs), ', '.join('%s %d' % kv
          for kv in sorted(counts.items()))), file=sys.stderr)
    skipped = {}
    for byte, name in regs:
        kind, inst, why = classify(name)
        if kind == 'skip':
            m = re.match(r'^([A-Za-z_]+?)\d*_', name + '_')
            block = m.group(1) if m else name
            skipped.setdefault((block, why), 0)
            skipped[(block, why)] += 1
    for (block, why), n in sorted(skipped.items()):
        print('  skip %-20s %4d  %s' % (block, n, why), file=sys.stderr)
    return 0


if __name__ == '__main__':
    sys.exit(main())
