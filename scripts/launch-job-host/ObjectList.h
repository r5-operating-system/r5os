/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-job.cpp: only what Job.cpp uses. */
#pragma once

#include <vector>

#include <OS.h>


template<class T>
class BObjectList {
public:
	BObjectList(int32) {}
	bool AddItem(T* item) { fItems.push_back(item); return true; }
	int32 CountItems() const { return fItems.size(); }
	T* ItemAt(int32 index) const { return fItems[index]; }
	void MakeEmpty() { fItems.clear(); }

private:
	std::vector<T*> fItems;
};
