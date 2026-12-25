/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef STORED_UIDS_H
#define STORED_UIDS_H


#include <stdint.h>

#include <iterator>
#include <map>
#include <string>
#include <vector>

#include <SupportDefs.h>


/*!	The UIDs of the messages that a folder has, or had, a file for. Only one
	of these can have been deleted by the person: a message that was never
	stored here has no file either. That one is in the list does not say it
	was deleted: see IMAPFolder::_FindMissing().

	Kept as ranges, since a folder can have very many messages. As text they
	are "<UIDVALIDITY> (1:500,502)".
*/
class StoredUIDs {
public:
	void Clear()
	{
		fRanges.clear();
	}

	bool IsEmpty() const
	{
		return fRanges.empty();
	}

	bool Contains(uint32 uid) const
	{
		RangeMap::const_iterator next = fRanges.upper_bound(uid);
		return next != fRanges.begin() && std::prev(next)->second >= uid;
	}

	//!	Returns false when \a uid is there already, or is no UID.
	bool Add(uint32 uid)
	{
		if (uid == 0 || Contains(uid))
			return false;

		RangeMap::iterator next = fRanges.upper_bound(uid);
		uint32 last = uid;
		if (next != fRanges.end() && next->first - 1 == uid) {
			last = next->second;
			next = fRanges.erase(next);
		}
		if (next != fRanges.begin() && std::prev(next)->second == uid - 1)
			std::prev(next)->second = last;
		else
			fRanges[uid] = last;
		return true;
	}

	//!	Returns false when \a uid is not there.
	bool Remove(uint32 uid)
	{
		if (!Contains(uid))
			return false;

		RangeMap::iterator range = std::prev(fRanges.upper_bound(uid));
		uint32 first = range->first;
		uint32 last = range->second;
		if (first == uid)
			fRanges.erase(range);
		else
			range->second = uid - 1;
		if (last != uid)
			fRanges[uid + 1] = last;
		return true;
	}

	void Get(std::vector<uint32>& uids) const
	{
		uids.clear();
		RangeMap::const_iterator range = fRanges.begin();
		for (; range != fRanges.end(); range++) {
			for (uint64 uid = range->first; uid <= range->second; uid++)
				uids.push_back((uint32)uid);
		}
	}

	std::string ToString(uint32 uidValidity) const
	{
		std::string text = std::to_string(uidValidity) + " (";
		RangeMap::const_iterator range = fRanges.begin();
		for (; range != fRanges.end(); range++) {
			if (range != fRanges.begin())
				text += ',';
			text += std::to_string(range->first);
			if (range->second != range->first)
				text += ":" + std::to_string(range->second);
		}
		return text + ")";
	}

	/*!	Returns false, and leaves the set empty, when the text is not whole
		or is about another \a uidValidity.
	*/
	bool SetTo(const std::string& text, uint32 uidValidity)
	{
		fRanges.clear();
		size_t position = 0;
		uint32 validity;
		if (!_ReadNumber(text, position, validity) || validity != uidValidity
			|| text.compare(position, 2, " (") != 0)
			return false;
		position += 2;

		RangeMap ranges;
		uint32 previous = 0;
		if (text.compare(position, std::string::npos, ")") == 0)
			return true;
		while (true) {
			uint32 first;
			if (!_ReadNumber(text, position, first) || first <= previous)
				return false;
			uint32 last = first;
			if (position < text.size() && text[position] == ':') {
				position++;
				if (!_ReadNumber(text, position, last) || last <= first)
					return false;
			}
			ranges[first] = last;
			previous = last;

			if (text.compare(position, std::string::npos, ")") == 0)
				break;
			if (position >= text.size() || text[position++] != ',')
				return false;
		}
		fRanges.swap(ranges);
		return true;
	}

private:
	// First UID -> last UID; ranges never touch.
	typedef std::map<uint32, uint32> RangeMap;

	static bool _ReadNumber(const std::string& text, size_t& position,
		uint32& number)
	{
		size_t start = position;
		uint64 value = 0;
		while (position < text.size() && text[position] >= '0'
			&& text[position] <= '9') {
			value = value * 10 + (text[position++] - '0');
			if (value > UINT32_MAX)
				return false;
		}
		number = (uint32)value;
		return position > start;
	}

	RangeMap	fRanges;
};


#endif	// STORED_UIDS_H
