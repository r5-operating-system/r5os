/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host stand-in for the kernel's Vector.
 */
#ifndef TOUCH_HOST_VECTOR_H
#define TOUCH_HOST_VECTOR_H


#include <vector>

#include "Driver.h"


template<typename Value>
class Vector {
public:
	Vector(int32 = 0) {}

	status_t PushBack(const Value& value)
		{ fValues.push_back(value); return B_OK; }
	void PopBack() { fValues.pop_back(); }
	int32 Count() const { return fValues.size(); }
	bool IsEmpty() const { return fValues.empty(); }
	void MakeEmpty() { fValues.clear(); }
	// like the kernel's, the address of the first element of an empty one
	// may be taken
	Value& ElementAt(int32 index) { return fValues.data()[index]; }
	const Value& ElementAt(int32 index) const { return fValues.data()[index]; }
	Value& operator[](int32 index) { return fValues.data()[index]; }
	const Value& operator[](int32 index) const { return fValues.data()[index]; }

private:
	std::vector<Value> fValues;
};


#endif	// TOUCH_HOST_VECTOR_H
