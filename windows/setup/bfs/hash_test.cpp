/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	r5-hash-test: hash_remove_current() of fs_shell's hash table, for every
	way to remove some of 10 elements in 2 buckets while hash_next() goes
	through them. Each element must come by once, and exactly the removed ones
	may be gone. Haiku's own version also dropped the elements before the
	removed one, and skipped the rest of a bucket.
*/


#include "hash.h"

#include <stddef.h>
#include <stdio.h>


using namespace FSShell;


static const uint32_t kElements = 10;
static const uint32_t kBuckets = 2;


struct Element {
	Element*	next;
	uint32_t	key;
};


static int
compare_element(void* element, const void* key)
{
	return ((Element*)element)->key == *(const uint32_t*)key ? 0 : 1;
}


static uint32_t
hash_element_key(void* element, const void* key, uint32_t range)
{
	uint32_t value = element != NULL ? ((Element*)element)->key
		: *(const uint32_t*)key;
	return value % range;
}


static bool
test(uint32_t removed)
{
	hash_table* table = hash_init(kBuckets, offsetof(Element, next),
		&compare_element, &hash_element_key);
	if (table == NULL)
		return false;
	Element elements[kElements];
	for (uint32_t i = 0; i < kElements; i++) {
		elements[i].key = i;
		hash_insert(table, &elements[i]);
	}

	uint32_t seen = 0;
	bool ok = true;
	hash_iterator iterator;
	hash_open(table, &iterator);
	Element* element;
	uint32_t steps = 0;
	while ((element = (Element*)hash_next(table, &iterator)) != NULL
		&& steps++ <= kElements) {
		uint32_t bit = 1u << element->key;
		ok = ok && (seen & bit) == 0;
		seen |= bit;
		if ((removed & bit) != 0)
			hash_remove_current(table, &iterator);
	}
	hash_close(table, &iterator, false);
	ok = ok && seen == (1u << kElements) - 1;

	for (uint32_t i = 0; i < kElements; i++) {
		bool there = hash_lookup(table, &i) == &elements[i];
		ok = ok && there == ((removed & (1u << i)) == 0);
	}
	hash_uninit(table);
	return ok;
}


int
main()
{
	int failed = 0;
	for (uint32_t removed = 0; removed < (1u << kElements); removed++) {
		if (!test(removed) && failed++ < 5)
			fprintf(stderr, "removing 0x%x: wrong\n", (unsigned)removed);
	}
	printf("hash_remove_current(): %d of %u ways to remove wrong\n", failed,
		1u << kElements);
	return failed == 0 ? 0 : 1;
}
