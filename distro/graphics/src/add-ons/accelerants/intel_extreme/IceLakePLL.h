/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef ICELAKEPLL_H
#define ICELAKEPLL_H


// read32() comes from accelerant.h, or from the host test.
#include "intel_extreme.h"


/*!	The clock in kHz that an Ice Lake PLL gives with these two registers; on a
	DisplayPort link that is the link rate / 10 (270000 for 2.7 Gbit/s).
	\a reference is the one of the DSSM register, in kHz.
	0 when the dividers are not ones that exist.
	The formula is the one of Linux 6.18, intel_dpll_mgr.c,
	icl_ddi_combo_pll_get_freq().
*/
static inline uint32
ice_lake_pll_clock(uint32 cfgcr0, uint32 cfgcr1, uint32 reference)
{
	// the PLL halves this one by itself
	if (reference == 38400)
		reference = 19200;

	uint32 divider = 5;
	switch (cfgcr1 & TGL_DPLL_PDIV) {
		case TGL_DPLL_PDIV_2:
			divider *= 2;
			break;
		case TGL_DPLL_PDIV_3:
			divider *= 3;
			break;
		case TGL_DPLL_PDIV_5:
			divider *= 5;
			break;
		case TGL_DPLL_PDIV_7:
			divider *= 7;
			break;
		default:
			return 0;
	}
	switch (cfgcr1 & TGL_DPLL_KDIV) {
		case TGL_DPLL_KDIV_1:
			break;
		case TGL_DPLL_KDIV_2:
			divider *= 2;
			break;
		case TGL_DPLL_KDIV_3:
			divider *= 3;
			break;
		default:
			return 0;
	}
	if ((cfgcr1 & TGL_DPLL_QDIV_ENABLE) != 0) {
		divider *= (cfgcr1 & TGL_DPLL_QDIV_RATIO) >> TGL_DPLL_QDIV_RATIO_SHIFT;
		if (divider == 0)
			return 0;
	}

	const uint32 fraction
		= (cfgcr0 & TGL_DPLL_DCO_FRACTION) >> TGL_DPLL_DCO_FRACTION_SHIFT;
	const uint32 dco = (cfgcr0 & TGL_DPLL_DCO_INTEGER) * reference
		+ fraction * reference / 0x8000;
	return dco / divider;
}


/*!	The DisplayPort link rate / 10, in kHz, that the firmware set for a port of
	an Ice Lake. 0 when it is not known: ports C to F have PLLs of another kind,
	and a port with a clock outside DisplayPort's rates has another signal.
*/
static inline uint32
ice_lake_link_rate(port_index port, uint32 reference)
{
	if (port != INTEL_PORT_A && port != INTEL_PORT_B)
		return 0;

	const uint32 pll = (read32(TGL_DPCLKA_CFGCR0)
		>> ((port - INTEL_PORT_A) * TGL_DPCLKA_DDIB_CLOCK_SELECT_SHIFT)) & 3;
	if (pll > 1 || (read32(ICL_DPLL_ENABLE(pll)) & TGL_DPLL_ENABLE) == 0)
		return 0;

	const uint32 rate = ice_lake_pll_clock(read32(ICL_DPLL_CFGCR0(pll)),
		read32(ICL_DPLL_CFGCR1(pll)), reference);
	return rate >= 162000 && rate <= 810000 ? rate : 0;
}


#endif	// ICELAKEPLL_H
