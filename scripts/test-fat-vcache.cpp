/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the inode map of the FAT driver (vcache.cpp, #6578). It keeps
 * for each inode number where its entry is on the disk. When a file is moved
 * or removed, its number gets another place, and that must also work when
 * there is no memory: the entry was lost then, and its number could go to
 * another file. The rest compares the map with a simple one after many random
 * changes. Numbers and places are chosen so that many share a hash value.
 */


// before vcache.cpp, which has a macro hash()
#include <map>
#include <random>

#include "vcache.cpp"


bool gNoMemory = false;

static int sErrors;


static void
check(bool ok, const char* what)
{
	if (ok)
		return;
	if (sErrors++ < 10)
		printf("FAIL %s\n", what);
}


struct place {
	ino_t	loc;
	bool	constructed;
};
typedef std::map<ino_t, place> Model;


static void
compare(mount* vol, const Model& model)
{
	size_t byVnid = 0;
	size_t byLoc = 0;
	for (uint32 i = 0; i < vol->vcache.cache_size; i++) {
		for (vcache_entry* e = vol->vcache.by_vnid[i]; e; e = e->next_vnid)
			byVnid++;
		for (vcache_entry* e = vol->vcache.by_loc[i]; e; e = e->next_loc) {
			byLoc++;
			check(hash(e->loc) == i, "an entry is in the list of its place");
			check(e->next_loc == NULL || e->loc < e->next_loc->loc,
				"the list of places is sorted");
		}
	}
	check(byVnid == model.size(), "the count by number");
	check(byLoc == model.size(), "the count by place");

	for (const auto& [vnid, expected] : model) {
		ino_t loc = 0;
		ino_t found = 0;
		bool constructed = !expected.constructed;
		check(vcache_vnid_to_loc(vol, vnid, &loc) == B_OK
			&& loc == expected.loc, "the place of a number");
		check(vcache_loc_to_vnid(vol, expected.loc, &found) == B_OK
			&& found == vnid, "the number of a place");
		check(vcache_get_constructed(vol, vnid, &constructed) == B_OK
			&& constructed == expected.constructed, "the constructed mark");
	}
	check(vol->vcache.lock.count == 0, "the lock is free");
}


static void
test_no_memory(mount* vol)
{
	Model model;
	check(add_to_vcache(vol, 5, 5) == B_OK, "add");
	check(add_to_vcache(vol, 517, 517) == B_OK, "add with the same hash");
	vcache_set_constructed(vol, 5);
	model[5] = {5, true};
	model[517] = {517, false};
	compare(vol, model);

	gNoMemory = true;
	check(add_to_vcache(vol, 6, 6) == ENOMEM, "add without memory fails");
	check(vcache_set_entry(vol, 7, 7) == ENOMEM,
		"a new entry without memory fails");
	compare(vol, model);
	check(vcache_set_entry(vol, 5, 1029) == B_OK, "move without memory");
	model[5].loc = 1029;
	compare(vol, model);
	check(vcache_set_entry(vol, 5, 1029) == B_OK, "move to the same place");
	compare(vol, model);
	gNoMemory = false;

	remove_from_vcache(vol, 5);
	remove_from_vcache(vol, 517);
	model.clear();
	compare(vol, model);
}


static void
test_random(mount* vol)
{
	std::mt19937 random(6578);
	Model model;
	std::map<ino_t, ino_t> used;
	for (int i = 0; i < 20000; i++) {
		// 8 hash values, 64 of each
		const ino_t vnid = random() % 8 + 512 * (random() % 64);
		const ino_t loc = random() % 8 + 512 * (random() % 64);
		const auto entry = model.find(vnid);
		gNoMemory = random() % 4 == 0;
		if (entry != model.end() && random() % 4 == 0) {
			check(remove_from_vcache(vol, vnid) == B_OK, "remove");
			used.erase(entry->second.loc);
			model.erase(entry);
		} else if (entry != model.end() && random() % 4 == 0) {
			entry->second.constructed = !entry->second.constructed;
			vcache_set_constructed(vol, vnid, entry->second.constructed);
		} else if (used.count(loc) == 0) {
			status_t status = vcache_set_entry(vol, vnid, loc);
			if (entry != model.end()) {
				check(status == B_OK, "move");
				used.erase(entry->second.loc);
				entry->second.loc = loc;
				used[loc] = vnid;
			} else if (gNoMemory) {
				check(status == ENOMEM, "a new entry without memory");
			} else {
				check(status == B_OK, "a new entry");
				model[vnid] = {loc, false};
				used[loc] = vnid;
			}
		}
		if (i % 50 == 0)
			compare(vol, model);
	}
	gNoMemory = false;
	compare(vol, model);
}


int
main()
{
	fs_volume volume = {1};
	mount vol = {};
	vol.mnt_fsvolume = &volume;
	if (init_vcache(&vol) != B_OK)
		return 1;
	test_no_memory(&vol);
	test_random(&vol);
	uninit_vcache(&vol);
	printf("%s: %d errors\n", sErrors == 0 ? "PASS" : "FAIL", sErrors);
	return sErrors == 0 ? 0 : 1;
}
