/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rule for walking down a PCI-to-PCI bridge to its secondary bus
 * (issue #5261). A bridge the firmware left unassigned, such as a
 * Thunderbolt hot plug port in "BIOS Assist" mode, can read secondary bus
 * 0, its own bus or a bus that was already walked. Following that number
 * walks the tree again from there and never ends: on a ThinkPad X1 Carbon
 * Gen 8 the IRQ routing walk recursed until the kernel stack overflowed
 * (double fault). Buses are numbered depth first, so the buses below a
 * bridge always have higher numbers than the bridge's own bus (the
 * secondary/subordinate bus number registers of the PCI-to-PCI bridge
 * specification). A secondary bus that is not above it, or that was
 * already seen, is not followed.
 *
 * Used by the PCI bus manager and the ACPI IRQ routing; the logic also
 * builds on a host for distro/tests/kernel/pci_bus_walk_test.cpp.
 */
#ifndef _R5_PCI_BUS_WALK_H
#define _R5_PCI_BUS_WALK_H


#ifdef R5_PCI_BUS_WALK_HOST_TEST
#	include <stdint.h>
#	include <string.h>
typedef uint8_t uint8;
typedef uint32_t uint32;
#else
#	include <SupportDefs.h>
#	include <string.h>
#endif


//! One bit per bus number of a PCI domain.
typedef struct r5_pci_bus_set {
	uint32	bits[256 / 32];
} r5_pci_bus_set;


static inline void
r5_pci_bus_set_clear(r5_pci_bus_set* set)
{
	memset(set, 0, sizeof(*set));
}


static inline bool
r5_pci_bus_set_contains(const r5_pci_bus_set* set, uint8 bus)
{
	return (set->bits[bus / 32] & (1u << (bus % 32))) != 0;
}


static inline void
r5_pci_bus_set_add(r5_pci_bus_set* set, uint8 bus)
{
	set->bits[bus / 32] |= 1u << (bus % 32);
}


/*!	Why the walk must not go from \a bus down to \a secondary, or NULL when
	it may. \a visited is the set of buses walked so far, or NULL. A
	secondary bus of 0xff (inactive) is left to the caller, as each walker
	already handled it its own way.
*/
static inline const char*
r5_pci_secondary_bus_problem(uint8 bus, uint8 secondary,
	const r5_pci_bus_set* visited)
{
	if (secondary == 0)
		return "secondary bus 0 (not assigned)";
	if (secondary <= bus)
		return "secondary bus not above the bridge's own bus";
	if (visited != NULL && r5_pci_bus_set_contains(visited, secondary))
		return "secondary bus already walked";
	return NULL;
}


#endif	// _R5_PCI_BUS_WALK_H
