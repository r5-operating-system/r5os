/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test for <r5_pci_bus_walk.h> (issue #5261). It walks made-up PCI
 * trees the way ensure_all_functions_matched() and PCI::_DiscoverBus() do,
 * with the rule of the header, and checks that every walk ends and visits
 * every real bus once. The X1 Carbon Gen 8 tree in "Thunderbolt BIOS
 * Assist" mode is the case that overflowed the kernel stack: a hot plug
 * bridge on bus 6 that reads secondary bus 0.
 *
 * Builds and runs on a Linux host, without Haiku:
 *   g++ -std=c++17 -Wall -DR5_PCI_BUS_WALK_HOST_TEST \
 *       -Idistro/kernel/headers/private/kernel \
 *       distro/tests/kernel/pci_bus_walk_test.cpp -o /tmp/pci_bus_walk_test
 *   /tmp/pci_bus_walk_test
 */


#include <r5_pci_bus_walk.h>

#include <stdio.h>

#include <map>
#include <vector>


// bus -> the secondary bus numbers of the bridges on it
typedef std::map<int, std::vector<int> > Tree;


static int sCalls;
static int sMaxDepth;
static int sSkipped;
static int sVisits[256];


static void
walk(const Tree& tree, uint8 bus, r5_pci_bus_set* visited, int depth)
{
	if (++sCalls > 10000 || depth > 300)
		return;
	if (depth > sMaxDepth)
		sMaxDepth = depth;
	sVisits[bus]++;
	r5_pci_bus_set_add(visited, bus);

	Tree::const_iterator it = tree.find(bus);
	if (it == tree.end())
		return;
	for (size_t i = 0; i < it->second.size(); i++) {
		uint8 secondary = (uint8)it->second[i];
		if (secondary == 0xff)
			continue;
		if (r5_pci_secondary_bus_problem(bus, secondary, visited) != NULL) {
			sSkipped++;
			continue;
		}
		walk(tree, secondary, visited, depth + 1);
	}
}


static bool
check(const char* name, const Tree& tree, int expectedBuses,
	int expectedSkipped)
{
	sCalls = sMaxDepth = sSkipped = 0;
	for (int i = 0; i < 256; i++)
		sVisits[i] = 0;
	r5_pci_bus_set visited;
	r5_pci_bus_set_clear(&visited);
	walk(tree, 0, &visited, 0);

	int buses = 0;
	bool once = true;
	for (int i = 0; i < 256; i++) {
		if (sVisits[i] > 0)
			buses++;
		if (sVisits[i] > 1)
			once = false;
	}
	bool ok = sCalls <= 10000 && once && buses == expectedBuses
		&& sSkipped == expectedSkipped;
	printf("%s %s: %d buses, %d calls, depth %d, %d bridges skipped\n",
		ok ? "PASS" : "FAIL", name, buses, sCalls, sMaxDepth, sSkipped);
	return ok;
}


int
main()
{
	bool ok = true;

	// The X1 Carbon Gen 8 with Assist off: root port 0:1d.4 -> 5 (Alpine
	// Ridge upstream) -> 6: NHI port 6:0 (7), hot plug 6:1 (8), xHCI port
	// 6:2 (0x39), hot plug 6:4 (0x3a). Other root ports -> 2, 3, 4.
	Tree normal;
	normal[0] = { 2, 3, 4, 5 };
	normal[5] = { 6 };
	normal[6] = { 7, 8, 0x39, 0x3a };
	ok &= check("x1 assist off", normal, 10, 0);

	// Assist on: the hot plug bridges were left unassigned and read
	// secondary bus 0. Without the rule this walk never ends.
	Tree assist = normal;
	assist[6] = { 7, 0, 0x39, 0 };
	ok &= check("x1 assist on, secondary 0", assist, 8, 2);

	// A bridge that reads its own bus, one that points back up, and two
	// bridges that claim the same bus.
	Tree broken;
	broken[0] = { 1, 2 };
	broken[1] = { 1 };
	broken[2] = { 1, 3 };
	broken[3] = { 2 };
	ok &= check("own bus, back up, shared bus", broken, 4, 3);

	// Inactive secondary bus 0xff is the caller's case: not walked.
	Tree inactive;
	inactive[0] = { 0xff, 1 };
	ok &= check("inactive bridge", inactive, 2, 0);

	// The rule on its own.
	r5_pci_bus_set set;
	r5_pci_bus_set_clear(&set);
	r5_pci_bus_set_add(&set, 255);
	ok &= r5_pci_bus_set_contains(&set, 255)
		&& !r5_pci_bus_set_contains(&set, 254)
		&& r5_pci_secondary_bus_problem(6, 0, NULL) != NULL
		&& r5_pci_secondary_bus_problem(6, 6, NULL) != NULL
		&& r5_pci_secondary_bus_problem(6, 5, NULL) != NULL
		&& r5_pci_secondary_bus_problem(6, 7, NULL) == NULL
		&& r5_pci_secondary_bus_problem(6, 255, &set) != NULL;
	printf("%s rule\n", ok ? "PASS" : "FAIL");

	printf("%s\n", ok ? "ALL PASS" : "FAILED");
	return ok ? 0 : 1;
}
