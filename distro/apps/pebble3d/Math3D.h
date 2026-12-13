/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * WavePebble 3D: the little vector maths the camera and the renderer need.
 * Matrices are column-major, as GLSL reads them: m[column * 4 + row].
 */
#ifndef WAVEPEBBLE3D_MATH3D_H
#define WAVEPEBBLE3D_MATH3D_H


#include <math.h>
#include <string.h>


struct Point3 {
	float x, y, z;
};


static inline Point3
make3(float x, float y, float z)
{
	Point3 v = {x, y, z};
	return v;
}


static inline Point3 add3(Point3 a, Point3 b) { return make3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline Point3 sub3(Point3 a, Point3 b) { return make3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline Point3 scale3(Point3 a, float s) { return make3(a.x * s, a.y * s, a.z * s); }
static inline float dot3(Point3 a, Point3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }


static inline Point3
cross3(Point3 a, Point3 b)
{
	return make3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}


static inline Point3
normalize3(Point3 a)
{
	float length = sqrtf(dot3(a, a));
	return length > 0 ? scale3(a, 1.0f / length) : a;
}


// out = a * b
static inline void
multiply4(float out[16], const float a[16], const float b[16])
{
	float result[16];
	for (int column = 0; column < 4; column++) {
		for (int row = 0; row < 4; row++) {
			float sum = 0;
			for (int k = 0; k < 4; k++)
				sum += a[k * 4 + row] * b[column * 4 + k];
			result[column * 4 + row] = sum;
		}
	}
	memcpy(out, result, sizeof(result));
}


// A right-handed view matrix looking from eye at target.
static inline void
look_at(float out[16], Point3 eye, Point3 target, Point3 up)
{
	Point3 forward = normalize3(sub3(target, eye));
	Point3 right = normalize3(cross3(forward, up));
	Point3 trueUp = cross3(right, forward);
	float m[16] = {
		right.x, trueUp.x, -forward.x, 0,
		right.y, trueUp.y, -forward.y, 0,
		right.z, trueUp.z, -forward.z, 0,
		-dot3(right, eye), -dot3(trueUp, eye), dot3(forward, eye), 1
	};
	memcpy(out, m, sizeof(m));
}


// A perspective projection for Vulkan: depth from 0 to 1, y pointing down
// in the framebuffer, so the picture is upright.
static inline void
perspective_vulkan(float out[16], float fovY, float aspect, float zNear, float zFar)
{
	float f = 1.0f / tanf(fovY / 2);
	float m[16] = {
		f / aspect, 0, 0, 0,
		0, -f, 0, 0,
		0, 0, zFar / (zNear - zFar), -1,
		0, 0, zNear * zFar / (zNear - zFar), 0
	};
	memcpy(out, m, sizeof(m));
}


#endif	// WAVEPEBBLE3D_MATH3D_H
