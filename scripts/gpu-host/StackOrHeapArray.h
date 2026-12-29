/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The host's StackOrHeapArray.h for the GPU tests.
 */

#ifndef HOST_STACK_OR_HEAP_ARRAY_H
#define HOST_STACK_OR_HEAP_ARRAY_H

#include <vector>


/* Always on the heap, so the address sanitizer sees both ends. */
template<typename Type, int StackSize>
class BStackOrHeapArray {
public:
	BStackOrHeapArray(size_t count) : fData(count) {}
	bool IsValid() const { return true; }
	operator Type*() { return fData.data(); }

private:
	std::vector<Type> fData;
};

#endif
