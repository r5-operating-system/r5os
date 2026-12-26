/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Untangle.
 */


#include "UntangleGame.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>

#include <algorithm>


typedef UntangleGame::Place Place;


// On which side of the line from `a` to `b` is `c`: -1, 0 (on it) or 1.
static int
side_of(const Place& a, const Place& b, const Place& c)
{
	const int64_t cross = (int64_t)(b.x - a.x) * (c.y - a.y)
		- (int64_t)(b.y - a.y) * (c.x - a.x);
	return cross > 0 ? 1 : cross < 0 ? -1 : 0;
}


// Whether `c`, a point on the endless line through `a` and `b`, is between
// them.
static bool
is_between(const Place& a, const Place& b, const Place& c)
{
	return c.x >= std::min(a.x, b.x) && c.x <= std::max(a.x, b.x)
		&& c.y >= std::min(a.y, b.y) && c.y <= std::max(a.y, b.y);
}


// Touching counts too, or a puzzle could be solved by laying points on
// lines.
static bool
lines_cross(const Place& a, const Place& b, const Place& c, const Place& d)
{
	const int abc = side_of(a, b, c);
	const int abd = side_of(a, b, d);
	const int cda = side_of(c, d, a);
	const int cdb = side_of(c, d, b);
	if (abc * abd < 0 && cda * cdb < 0)
		return true;
	return (abc == 0 && is_between(a, b, c))
		|| (abd == 0 && is_between(a, b, d))
		|| (cda == 0 && is_between(c, d, a))
		|| (cdb == 0 && is_between(c, d, b));
}


UntangleGame::UntangleGame()
	:
	fPoints(0),
	fCrossings(0)
{
	fHistory.Start(std::vector<Place>());
}


bool
UntangleGame::Start(int points, const char* puzzle)
{
	if (points < 4 || points > kMaxPoints || puzzle == NULL)
		return false;
	std::vector<Line> lines;
	while (*puzzle != '\0') {
		char* end;
		if (!isdigit((unsigned char)*puzzle))
			return false;
		const long from = strtol(puzzle, &end, 10);
		if (*end != '-' || !isdigit((unsigned char)end[1]))
			return false;
		const long to = strtol(end + 1, &end, 10);
		if (from < 0 || from >= points || to < 0 || to >= points
			|| from == to || (*end != ',' && *end != '\0'))
			return false;
		const Line line = { (int)from, (int)to };
		lines.push_back(line);
		puzzle = *end == ',' ? end + 1 : end;
	}
	if (lines.empty())
		return false;

	std::vector<Place> places;
	for (int i = 0; i < points; i++) {
		const double angle = i * 2 * M_PI / points;
		const Place place = {
			(int32_t)(kField * (0.5 + 0.44 * sin(angle))),
			(int32_t)(kField * (0.5 - 0.44 * cos(angle))) };
		places.push_back(place);
	}
	fPoints = points;
	fLines = lines;
	fHistory.Start(places);
	_Update();
	return true;
}


bool
UntangleGame::SetPlaces(const std::vector<Place>& places)
{
	if ((int)places.size() != fPoints)
		return false;
	for (size_t i = 0; i < places.size(); i++) {
		if (places[i].x < 0 || places[i].x > kField || places[i].y < 0
			|| places[i].y > kField)
			return false;
	}
	fHistory.Add(places);
	_Update();
	return true;
}


bool
UntangleGame::Move(int point, Place to)
{
	if (point < 0 || point >= fPoints)
		return false;
	to.x = std::max((int32_t)0, std::min(to.x, (int32_t)kField));
	to.y = std::max((int32_t)0, std::min(to.y, (int32_t)kField));
	std::vector<Place> places = Places();
	if (places[point].x == to.x && places[point].y == to.y)
		return false;
	places[point] = to;
	fHistory.Add(places);
	_Update();
	return true;
}


bool
UntangleGame::Undo()
{
	if (!fHistory.Undo())
		return false;
	_Update();
	return true;
}


bool
UntangleGame::Redo()
{
	if (!fHistory.Redo())
		return false;
	_Update();
	return true;
}


bool
UntangleGame::Restart()
{
	if (!fHistory.GoTo(0))
		return false;
	_Update();
	return true;
}


int
UntangleGame::FindCrossings(const std::vector<Place>& places,
	std::vector<bool>& crossed) const
{
	int count = 0;
	crossed.assign(fLines.size(), false);
	for (size_t i = 0; i < fLines.size(); i++) {
		const Line& one = fLines[i];
		for (size_t j = i + 1; j < fLines.size(); j++) {
			const Line& two = fLines[j];
			bool cross;
			int shared = -1;
			if (one.from == two.from || one.from == two.to)
				shared = one.from;
			else if (one.to == two.from || one.to == two.to)
				shared = one.to;
			if (shared >= 0) {
				// Two lines from one point only cross when they lie on
				// each other.
				const Place& start = places[shared];
				const Place& a = places[one.from == shared ? one.to
					: one.from];
				const Place& b = places[two.from == shared ? two.to
					: two.from];
				cross = side_of(start, a, b) == 0
					&& (is_between(start, a, b) || is_between(start, b, a));
			} else {
				cross = lines_cross(places[one.from], places[one.to],
					places[two.from], places[two.to]);
			}
			if (cross) {
				crossed[i] = true;
				crossed[j] = true;
				count++;
			}
		}
	}
	return count;
}


void
UntangleGame::_Update()
{
	std::vector<bool> crossed;
	fCrossings = FindCrossings(Places(), crossed);
}
