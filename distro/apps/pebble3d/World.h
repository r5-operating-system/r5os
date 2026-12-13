/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * WavePebble 3D: the pebbles in space (docs/design/PEBBLE-3D.md, "Physics").
 * Jolt Physics stays inside World.cpp; this header has no Jolt types. Only
 * the render thread calls a World.
 */
#ifndef WAVEPEBBLE3D_WORLD_H
#define WAVEPEBBLE3D_WORLD_H


#include <SupportDefs.h>

#include "Math3D.h"


// The box the pebbles live in, in metres. The floor is at y = 0, the back
// wall at z = -depth and the front at z = depth.
struct Room {
	float left;
	float right;
	float top;
	float depth;
};


// One pebble as the renderer draws it, between the last two physics steps.
struct PebbleDraw {
	float model[16];	// squash * rotation * size, then the position
	float normal[12];	// the normal matrix, three columns of four
	Point3 center;
	Point3 axisU;		// the stone's own x and y axes, times its radius:
	Point3 axisV;		// the shadow is that disc seen from the light
};


class World {
public:
								World(int32 maxPebbles);
								~World();

			status_t			InitCheck() const;

			// How big the stone is in metres, and its radius.
			float				Scale() const;
			float				Radius() const;

			void				SetRoom(const Room& room);
			void				StartOver();
			void				AddPebble(Point3 where);
			void				AddRandomPebble();

			// The pointer, as a ray in the world. Grab() returns true when
			// it holds a pebble; facing is the camera's forward direction,
			// so the pebble is carried on the plane facing the camera.
			bool				Grab(Point3 origin, Point3 direction,
									Point3 facing);
			void				MoveGrab(Point3 origin, Point3 direction);
			// click: the pointer did not move, so the pebble gets a push.
			void				Release(bool click);
			bool				IsHolding() const;
			// Where a ray meets the middle plane of the box (z = 0), inside
			// the box: where a click on empty space adds a pebble.
			Point3				PointInRoom(Point3 origin, Point3 direction) const;

			// Runs fixed steps of 1/120 s for this much time (at most 0.1 s).
			void				Advance(float seconds);

			int32				Draw(PebbleDraw* pebbles, int32 maximum) const;

private:
			struct Private;
			Private*			fPrivate;
};


#endif	// WAVEPEBBLE3D_WORLD_H
